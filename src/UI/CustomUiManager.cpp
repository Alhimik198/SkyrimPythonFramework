#include "UI/CustomUiManager.h"

#include "UI/NumberFormat.h"

#include <algorithm>
#include <cmath>

namespace SPF::UI
{
	namespace
	{
		constexpr std::size_t kMaxSurfaces = 128;
		constexpr std::size_t kMaxWidgetsPerSurface = 256;

		SurfaceKind ParseKind(std::string_view a_kindStr) noexcept
		{
			if (a_kindStr == "mcm") return SurfaceKind::kMcm;
			if (a_kindStr == "window") return SurfaceKind::kWindow;
			return SurfaceKind::kHud;
		}

		const char* KindToString(SurfaceKind a_kind) noexcept
		{
			switch (a_kind) {
			case SurfaceKind::kHud: return "hud";
			case SurfaceKind::kMcm: return "mcm";
			case SurfaceKind::kWindow: return "window";
			default: return "hud";
			}
		}

		float FiniteOr(const nlohmann::json& a_obj, const char* a_key, float a_default)
		{
			if (!a_obj.contains(a_key) || !a_obj[a_key].is_number()) return a_default;
			const float v = a_obj[a_key].get<float>();
			return std::isfinite(v) ? v : a_default;
		}

		WidgetSpec ParseWidget(const nlohmann::json& a_w, std::size_t a_index)
		{
			WidgetSpec spec;
			if (a_w.contains("id") && a_w["id"].is_string()) {
				spec.id = a_w["id"].get<std::string>();
			}
			if (spec.id.empty()) {
				spec.id = "w_" + std::to_string(a_index);
			}
			if (a_w.contains("kind") && a_w["kind"].is_string()) {
				spec.kind = a_w["kind"].get<std::string>();
			} else {
				spec.kind = "text";
			}
			if (a_w.contains("label") && a_w["label"].is_string()) {
				spec.label = a_w["label"].get<std::string>();
			}
			if (a_w.contains("text") && a_w["text"].is_string()) {
				spec.text = a_w["text"].get<std::string>();
			}
			if (a_w.contains("overlay_text") && a_w["overlay_text"].is_string()) {
				spec.overlayText = a_w["overlay_text"].get<std::string>();
			}
			if (a_w.contains("format") && a_w["format"].is_string()) {
				spec.format = SafeNumberFormat(a_w["format"].get<std::string>());
			}
			if (a_w.contains("bool_val") && a_w["bool_val"].is_boolean()) {
				spec.boolVal = a_w["bool_val"].get<bool>();
			} else if (a_w.contains("value") && a_w["value"].is_boolean()) {
				spec.boolVal = a_w["value"].get<bool>();
			}
			if (a_w.contains("int_val") && a_w["int_val"].is_number_integer()) {
				spec.intVal = a_w["int_val"].get<std::int32_t>();
			} else if (a_w.contains("value") && a_w["value"].is_number_integer()) {
				spec.intVal = a_w["value"].get<std::int32_t>();
			}
			if (a_w.contains("float_val") && a_w["float_val"].is_number()) {
				spec.floatVal = FiniteOr(a_w, "float_val", 0.0f);
			} else if (a_w.contains("value") && a_w["value"].is_number()) {
				spec.floatVal = FiniteOr(a_w, "value", 0.0f);
			}
			if (a_w.contains("value") && a_w["value"].is_string() && spec.text.empty()) {
				spec.text = a_w["value"].get<std::string>();
			}
			spec.minVal = FiniteOr(a_w, "min", 0.0f);
			spec.maxVal = FiniteOr(a_w, "max", 1.0f);
			if (spec.maxVal < spec.minVal) {
				std::swap(spec.minVal, spec.maxVal);
			}
			// Negative sizes keep ImGui semantics (-1 = stretch to the right edge).
			spec.width = std::clamp(FiniteOr(a_w, "width", 0.0f), -4096.0f, 4096.0f);
			spec.height = std::max(0.0f, FiniteOr(a_w, "height", 0.0f));
			if (a_w.contains("default_open") && a_w["default_open"].is_boolean()) {
				spec.defaultOpen = a_w["default_open"].get<bool>();
			}
			if (a_w.contains("color") && a_w["color"].is_array() && a_w["color"].size() >= 3) {
				for (std::size_t c = 0; c < 4; ++c) {
					if (c < a_w["color"].size() && a_w["color"][c].is_number()) {
						const float v = a_w["color"][c].get<float>();
						if (std::isfinite(v)) {
							spec.color[c] = std::clamp(v, 0.0f, 1.0f);
						}
					}
				}
			}
			if (a_w.contains("options") && a_w["options"].is_array()) {
				for (const auto& opt : a_w["options"]) {
					if (opt.is_string()) {
						spec.options.push_back(opt.get<std::string>());
					} else {
						spec.options.push_back(opt.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
					}
				}
			}
			return spec;
		}
	}

	CustomUiManager* CustomUiManager::GetSingleton()
	{
		static CustomUiManager instance;
		return &instance;
	}

	void CustomUiManager::RefreshVisibilityAtomicsLocked() noexcept
	{
		bool hud = false;
		bool win = false;
		for (const auto& [_, s] : surfaces_) {
			if (!s.visible) continue;
			if (s.kind == SurfaceKind::kHud) hud = true;
			else if (s.kind == SurfaceKind::kWindow) win = true;
		}
		hasVisibleHud_.store(hud, std::memory_order_release);
		hasVisibleWindow_.store(win, std::memory_order_release);
	}

	bool CustomUiManager::UpsertSurfaceFromJson(const std::string& a_specJson, std::string* a_errOut)
	{
		nlohmann::json parsed;
		try {
			parsed = nlohmann::json::parse(a_specJson);
		} catch (const std::exception& exc) {
			if (a_errOut) *a_errOut = exc.what();
			return false;
		}

		if (!parsed.is_object()) {
			if (a_errOut) *a_errOut = "Surface JSON must be an object";
			return false;
		}
		if (!parsed.contains("id") || !parsed["id"].is_string() || parsed["id"].get<std::string>().empty()) {
			if (a_errOut) *a_errOut = "Surface JSON missing non-empty string 'id'";
			return false;
		}

		SurfaceSpec spec;
		spec.id = parsed["id"].get<std::string>();
		spec.title = (parsed.contains("title") && parsed["title"].is_string())
			? parsed["title"].get<std::string>()
			: spec.id;
		spec.owner = (parsed.contains("owner") && parsed["owner"].is_string())
			? parsed["owner"].get<std::string>()
			: "";
		spec.kind = (parsed.contains("kind") && parsed["kind"].is_string())
			? ParseKind(parsed["kind"].get<std::string>())
			: SurfaceKind::kHud;
		spec.visible = (parsed.contains("visible") && parsed["visible"].is_boolean())
			? parsed["visible"].get<bool>()
			: true;
		spec.showInMenus = (parsed.contains("show_in_menus") && parsed["show_in_menus"].is_boolean())
			? parsed["show_in_menus"].get<bool>()
			: (spec.kind != SurfaceKind::kHud);
		spec.hideWhenPaused = (parsed.contains("hide_when_paused") && parsed["hide_when_paused"].is_boolean())
			? parsed["hide_when_paused"].get<bool>()
			: (spec.kind == SurfaceKind::kHud);
		spec.normalizedPos = (parsed.contains("normalized_pos") && parsed["normalized_pos"].is_boolean())
			? parsed["normalized_pos"].get<bool>()
			: (spec.kind == SurfaceKind::kHud);
		spec.posX = FiniteOr(parsed, "x", spec.kind == SurfaceKind::kHud ? 0.02f : 80.0f);
		spec.posY = FiniteOr(parsed, "y", spec.kind == SurfaceKind::kHud ? 0.05f : 80.0f);
		spec.pivotX = std::clamp(FiniteOr(parsed, "pivot_x", 0.0f), 0.0f, 1.0f);
		spec.pivotY = std::clamp(FiniteOr(parsed, "pivot_y", 0.0f), 0.0f, 1.0f);
		spec.width = std::max(0.0f, FiniteOr(parsed, "width", spec.kind == SurfaceKind::kWindow ? 420.0f : 0.0f));
		spec.height = std::max(0.0f, FiniteOr(parsed, "height", 0.0f));
		spec.bgAlpha = std::clamp(
			FiniteOr(parsed, "bg_alpha", spec.kind == SurfaceKind::kHud ? 0.55f : 0.92f),
			0.0f,
			1.0f);
		if (const float font = FiniteOr(parsed, "font_size", 0.0f); font > 0.0f) spec.fontSize = std::clamp(font, 8.0f, 200.0f);
		if (parsed.contains("order") && parsed["order"].is_number_integer()) {
			spec.order = parsed["order"].get<std::int32_t>();
		}

		if (parsed.contains("widgets") && parsed["widgets"].is_array()) {
			const auto& arr = parsed["widgets"];
			const std::size_t count = std::min(arr.size(), kMaxWidgetsPerSurface);
			spec.widgets.reserve(count);
			for (std::size_t i = 0; i < count; ++i) {
				if (arr[i].is_object()) {
					spec.widgets.push_back(ParseWidget(arr[i], i));
				}
			}
		}

		std::scoped_lock lk(mutex_);
		if (surfaces_.find(spec.id) == surfaces_.end() && surfaces_.size() >= kMaxSurfaces) {
			if (a_errOut) *a_errOut = "Maximum number of custom UI surfaces reached";
			return false;
		}
		surfaces_[spec.id] = std::move(spec);
		RefreshVisibilityAtomicsLocked();
		return true;
	}

	bool CustomUiManager::RemoveSurface(std::string_view a_id)
	{
		if (a_id.empty()) return false;
		std::scoped_lock lk(mutex_);
		const auto       erased = surfaces_.erase(std::string(a_id)) > 0;
		if (erased) {
			RefreshVisibilityAtomicsLocked();
		}
		return erased;
	}

	std::size_t CustomUiManager::ClearOwner(std::string_view a_owner)
	{
		if (a_owner.empty()) return 0;
		std::scoped_lock lk(mutex_);
		const auto       before = surfaces_.size();
		std::erase_if(surfaces_, [a_owner](const auto& a_kv) {
			return a_kv.second.owner == a_owner;
		});
		const auto removed = before - surfaces_.size();
		if (removed > 0) {
			RefreshVisibilityAtomicsLocked();
		}
		return removed;
	}

	void CustomUiManager::ClearAll()
	{
		std::scoped_lock lk(mutex_);
		surfaces_.clear();
		RefreshVisibilityAtomicsLocked();
	}

	bool CustomUiManager::SetSurfaceVisible(std::string_view a_id, bool a_visible)
	{
		if (a_id.empty()) return false;
		std::scoped_lock lk(mutex_);
		const auto       it = surfaces_.find(std::string(a_id));
		if (it == surfaces_.end()) return false;
		it->second.visible = a_visible;
		RefreshVisibilityAtomicsLocked();
		return true;
	}

	std::vector<std::pair<std::string, std::string>> CustomUiManager::HideAllInteractiveWindows()
	{
		std::vector<std::pair<std::string, std::string>> hidden;  // id, owner
		std::scoped_lock                                 lk(mutex_);
		for (auto& [id, s] : surfaces_) {
			if (s.kind == SurfaceKind::kWindow && s.visible) {
				s.visible = false;
				hidden.emplace_back(id, s.owner);
			}
		}
		if (!hidden.empty()) {
			RefreshVisibilityAtomicsLocked();
		}
		return hidden;
	}

	bool CustomUiManager::UpdateWidgetValue(
		std::string_view      a_surfaceId,
		std::string_view      a_widgetId,
		const nlohmann::json& a_value)
	{
		std::scoped_lock lk(mutex_);
		const auto       it = surfaces_.find(std::string(a_surfaceId));
		if (it == surfaces_.end()) return false;
		for (auto& w : it->second.widgets) {
			if (w.id != a_widgetId) continue;
			if (a_value.is_boolean()) {
				w.boolVal = a_value.get<bool>();
				return true;
			}
			if (a_value.is_number_integer()) {
				w.intVal = a_value.get<std::int32_t>();
				w.floatVal = static_cast<float>(w.intVal);
				return true;
			}
			if (a_value.is_number()) {
				const float f = a_value.get<float>();
				if (std::isfinite(f)) {
					w.floatVal = f;
					return true;
				}
				return false;
			}
			if (a_value.is_string()) {
				w.text = a_value.get<std::string>();
				return true;
			}
			return false;
		}
		return false;
	}

	bool CustomUiManager::HasAnyVisibleHud() const noexcept
	{
		return hasVisibleHud_.load(std::memory_order_acquire);
	}

	bool CustomUiManager::HasAnyVisibleInteractiveWindow() const noexcept
	{
		return hasVisibleWindow_.load(std::memory_order_acquire);
	}

	std::vector<SurfaceSpec> CustomUiManager::SnapshotByKind(SurfaceKind a_kind) const
	{
		std::vector<SurfaceSpec> out;
		{
			std::scoped_lock lk(mutex_);
			for (const auto& [_, s] : surfaces_) {
				if (s.kind == a_kind) {
					out.push_back(s);
				}
			}
		}
		std::sort(out.begin(), out.end(), [](const SurfaceSpec& a, const SurfaceSpec& b) {
			if (a.order != b.order) return a.order < b.order;
			if (a.title != b.title) return a.title < b.title;
			return a.id < b.id;
		});
		return out;
	}

	std::vector<nlohmann::json> CustomUiManager::ListSurfaceSummaries() const
	{
		std::vector<nlohmann::json> out;
		std::scoped_lock            lk(mutex_);
		out.reserve(surfaces_.size());
		for (const auto& [_, s] : surfaces_) {
			out.push_back(nlohmann::json{
				{ "id", s.id },
				{ "title", s.title },
				{ "owner", s.owner },
				{ "kind", KindToString(s.kind) },
				{ "visible", s.visible },
				{ "widget_count", s.widgets.size() }
			});
		}
		return out;
	}
}
