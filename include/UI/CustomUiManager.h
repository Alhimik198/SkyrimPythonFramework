#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

namespace SPF::UI
{
	enum class SurfaceKind
	{
		kHud,
		kMcm,
		kWindow
	};

	struct WidgetSpec
	{
		std::string               id;
		std::string               kind;
		std::string               label;
		std::string               text;
		std::string               overlayText;
		std::string               format;
		bool                      boolVal{ false };
		std::int32_t              intVal{ 0 };
		float                     floatVal{ 0.0f };
		float                     minVal{ 0.0f };
		float                     maxVal{ 1.0f };
		float                     width{ 0.0f };
		float                     height{ 0.0f };
		bool                      defaultOpen{ true };
		std::array<float, 4>      color{ 1.0f, 1.0f, 1.0f, 1.0f };
		std::vector<std::string>  options;
	};

	struct SurfaceSpec
	{
		std::string             id;
		std::string             title;
		std::string             owner;
		SurfaceKind             kind{ SurfaceKind::kHud };
		bool                    visible{ true };
		bool                    showInMenus{ false };
		bool                    hideWhenPaused{ true };
		bool                    normalizedPos{ true };
		float                   posX{ 0.02f };
		float                   posY{ 0.05f };
		float                   pivotX{ 0.0f };
		float                   pivotY{ 0.0f };
		float                   width{ 0.0f };
		float                   height{ 0.0f };
		float                   bgAlpha{ 0.55f };
		float                   fontSize{ 0.0f };  // before the size of the menu is applied; 0: that of the menu
		std::int32_t            order{ 0 };
		std::vector<WidgetSpec> widgets;
	};

	class CustomUiManager
	{
	public:
		static CustomUiManager* GetSingleton();

		bool        UpsertSurfaceFromJson(const std::string& a_specJson, std::string* a_errOut = nullptr);
		bool        RemoveSurface(std::string_view a_id);
		std::size_t ClearOwner(std::string_view a_owner);
		void        ClearAll();

		bool SetSurfaceVisible(std::string_view a_id, bool a_visible);
		std::vector<std::pair<std::string, std::string>> HideAllInteractiveWindows();
		bool UpdateWidgetValue(
			std::string_view      a_surfaceId,
			std::string_view      a_widgetId,
			const nlohmann::json& a_value);

		bool HasAnyVisibleHud() const noexcept;
		bool HasAnyVisibleInteractiveWindow() const noexcept;

		std::vector<SurfaceSpec>    SnapshotByKind(SurfaceKind a_kind) const;
		std::vector<nlohmann::json> ListSurfaceSummaries() const;

	private:
		CustomUiManager() = default;

		void RefreshVisibilityAtomicsLocked() noexcept;

		mutable std::mutex                           mutex_;
		std::unordered_map<std::string, SurfaceSpec> surfaces_;
		std::atomic<bool>                            hasVisibleHud_{ false };
		std::atomic<bool>                            hasVisibleWindow_{ false };
	};
}
