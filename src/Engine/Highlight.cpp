#include "Engine/Highlight.h"

#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"

#include <imgui.h>

#include <RE/B/BSEffectShaderData.h>
#include <RE/B/BSShaderProperty.h>
#include <RE/B/BSVisit.h>
#include <RE/S/State.h>

namespace SPF::Engine::Highlight
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		using Shader = RE::BSTSmartPointer<RE::BSEffectShaderData>;

		constexpr std::size_t kMostFrames = 200;

		Clock::time_point Until(float a_seconds)
		{
			const float seconds = std::isfinite(a_seconds) ? std::clamp(a_seconds, 0.1f, 600.0f) : 10.0f;
			return Clock::now() + std::chrono::milliseconds(static_cast<int>(seconds * 1000.0f));
		}

		struct Painted
		{
			Shader            shader;
			Clock::time_point until;
		};
		// Touched on the main thread only.
		std::unordered_map<RE::FormID, Painted> g_painted;
		std::map<Color, Shader>                 g_shaders;
		Clock::time_point                       g_next;
		std::atomic<bool>                       g_clear{ false };

		struct TimedFrame
		{
			Frame             frame;
			Clock::time_point until;
		};
		std::mutex              g_lock;
		std::vector<TimedFrame> g_frames;
		std::atomic<bool>       g_hasFrames{ false };

		// How to paint a thing comes from X-Ray, a mod of the same author.
		Shader ShaderOf(const Color& a_color)
		{
			if (const auto it = g_shaders.find(a_color); it != g_shaders.end()) return it->second;
			const auto* state = RE::BSGraphics::State::GetSingleton();
			const auto  white = state ? state->GetRuntimeData().defaultTextureWhite : nullptr;
			if (!white) return nullptr;
			Shader      made(new RE::BSEffectShaderData());
			const auto& [r, g, b] = a_color;
			made->baseTexture = white;
			made->fillColor = { r, g, b, 0.35f };
			made->rimColor = { r, g, b, 0.95f };
			made->baseFillScale = 1.0f;
			made->baseFillAlpha = 1.0f;
			made->baseRimAlpha = 1.0f;
			made->edgeExponent = 1.75f;
			made->srcBlend = RE::NiAlphaProperty::AlphaFunction::kSrcAlpha;
			made->destBlend = RE::NiAlphaProperty::AlphaFunction::kInvSrcAlpha;
			made->zTestFunc = RE::BSGraphics::DepthStencilDepthMode::kTest;
			return g_shaders.emplace(a_color, std::move(made)).first->second;
		}

		/// Gives the parts of a thing our colour, or takes it away. A glow of the game itself stays.
		void Dress(RE::FormID a_id, const Shader& a_shader)
		{
			const auto* ref = ObjectHandle::ResolveRefrByIdOnGameThread(a_id);
			auto*       root = ref && !ref->IsDeleted() && ref->Is3DLoaded() ? ref->Get3D(false) : nullptr;
			if (!root) return;
			RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geometry) {
				auto* shape = a_geometry->GetGeometryRuntimeData().shaderProperty.get();
				if (!shape || !shape->AcceptsEffectData()) return RE::BSVisit::BSVisitControl::kContinue;
				const auto* now = shape->effectData.get();
				const bool  ours = now && std::ranges::any_of(g_shaders, [&](const auto& s) { return s.second.get() == now; });
				if (now != a_shader.get() && (ours || (!now && a_shader))) shape->SetEffectShaderData(a_shader);
				return RE::BSVisit::BSVisitControl::kContinue;
			});
		}
	}

	bool Paint(std::vector<RE::FormID> a_refs, Color a_color, float a_seconds)
	{
		for (auto& part : a_color) part = std::isfinite(part) ? std::clamp(part, 0.0f, 1.0f) : 1.0f;
		return GameThreadDispatcher::GetSingleton()->RunSyncQuery<bool>("Highlight", [refs = std::move(a_refs), a_color, a_seconds]() {
			const auto shader = ShaderOf(a_color);
			if (!shader) return false;
			bool any = false;
			for (const auto id : refs) {
				const auto* ref = ObjectHandle::ResolveRefrByIdOnGameThread(id);
				if (!ref || !ref->Is3DLoaded()) continue;
				g_painted[id] = { shader, Until(a_seconds) };
				Dress(id, shader);
				any = true;
			}
			return any;
		}).value_or(false);
	}

	void AddFrame(Frame a_frame, float a_seconds)
	{
		std::scoped_lock lock(g_lock);
		if (g_frames.size() >= kMostFrames) g_frames.erase(g_frames.begin());
		g_frames.push_back({ std::move(a_frame), Until(a_seconds) });
		g_hasFrames = true;
	}

	void Clear()
	{
		g_clear = true;
		std::scoped_lock lock(g_lock);
		g_frames.clear();
		g_hasFrames = false;
	}

	void Forget()
	{
		g_painted.clear();
		std::scoped_lock lock(g_lock);
		g_frames.clear();
		g_hasFrames = false;
	}

	void OnFrame()
	{
		if (g_clear.exchange(false)) {
			for (const auto& [id, painted] : g_painted) Dress(id, nullptr);
			g_painted.clear();
		}
		const auto now = Clock::now();
		if (g_painted.empty() || now < g_next) return;
		g_next = now + std::chrono::milliseconds(250);
		std::erase_if(g_painted, [&](const auto& a_entry) {
			const bool over = now > a_entry.second.until;
			Dress(a_entry.first, over ? nullptr : a_entry.second.shader);  // again: the model may be a new one
			return over;
		});
	}

	bool HasFrames()
	{
		return g_hasFrames.load();
	}

	void DrawFrames()
	{
		if (!HasFrames()) return;
		auto* camera = RE::Main::WorldRootCamera();
		if (!camera) return;
		const auto       now = Clock::now();
		const auto       screen = ImGui::GetIO().DisplaySize;
		auto*            list = ImGui::GetBackgroundDrawList();
		std::scoped_lock lock(g_lock);
		std::erase_if(g_frames, [&](const TimedFrame& f) { return now > f.until; });
		g_hasFrames = !g_frames.empty();
		for (const auto& [frame, until] : g_frames) {
			std::optional<ImVec2> at[8];
			ImVec2                top(0.0f, 1e9f);
			for (int i = 0; i < 8; ++i) {
				const RE::NiPoint3 corner(i & 1 ? frame.high.x : frame.low.x, i & 2 ? frame.high.y : frame.low.y, i & 4 ? frame.high.z : frame.low.z);
				float              x = 0.0f, y = 0.0f, z = 0.0f;
				if (!camera->WorldPtToScreenPt3(corner, x, y, z, 1e-5f) || z <= 0.0f || std::abs(x) > 4.0f || std::abs(y) > 4.0f) continue;
				at[i] = ImVec2(x * screen.x, (1.0f - y) * screen.y);
				if (at[i]->y < top.y) top = *at[i];
			}
			const auto color = ImGui::ColorConvertFloat4ToU32(ImVec4(frame.color[0], frame.color[1], frame.color[2], 1.0f));
			for (int i = 0; i < 8; ++i) {
				for (const int bit : { 1, 2, 4 }) {
					if (!(i & bit) && at[i] && at[i | bit]) list->AddLine(*at[i], *at[i | bit], color, 2.0f);
				}
			}
			if (!frame.label.empty() && top.y < 1e8f) {
				const ImVec2 spot(top.x + 4.0f, top.y - ImGui::GetFontSize() - 2.0f);
				list->AddText(ImVec2(spot.x + 1.0f, spot.y + 1.0f), IM_COL32(0, 0, 0, 220), frame.label.c_str());
				list->AddText(spot, color, frame.label.c_str());
			}
		}
	}
}
