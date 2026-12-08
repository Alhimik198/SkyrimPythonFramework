#include "UI/ScriptEditor.h"
#include "Core/Paths.h"
#include "Engine/EventBridge.h"
#include "Runtime/RuntimeTelemetry.h"
#include "UI/Localization.h"

#include <fstream>
#include <imgui.h>
#include <nlohmann/json.hpp>

namespace SPF::UI
{
	namespace
	{
		constexpr std::size_t kMaxFileBytes = 2u * 1024u * 1024u;

		bool IsEditable(const std::filesystem::path& a_path)
		{
			const auto ext = a_path.extension().wstring();
			return ext == L".py" || ext == L".json" || ext == L".txt" || ext == L".md" || ext == L".ini";
		}

		int TextCallback(ImGuiInputTextCallbackData* a_data)
		{
			auto* str = static_cast<std::string*>(a_data->UserData);
			if (a_data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
				str->resize(static_cast<std::size_t>(a_data->BufTextLen));
				a_data->Buf = str->data();
			} else if (a_data->EventFlag == ImGuiInputTextFlags_CallbackEdit) {
				// Python wants spaces: turn an inserted tab into four spaces.
				for (int i = 0; i < a_data->BufTextLen; ++i) {
					if (a_data->Buf[i] == '\t') {
						a_data->DeleteChars(i, 1);
						a_data->InsertChars(i, "    ");
						i += 3;
					}
				}
			}
			return 0;
		}
	}

	ScriptEditor& ScriptEditor::Get()
	{
		static ScriptEditor inst;
		return inst;
	}

	void ScriptEditor::Open(const std::string& a_moduleId, const std::string& a_dirUtf8, const std::string& a_entry)
	{
		const std::filesystem::path dir(Core::Paths::Utf8ToWide(a_dirUtf8));
		open_ = true;
		ImGui::SetWindowFocus("###SPFScriptEditor");
		if (moduleId_ == a_moduleId && dir_ == dir && !current_.empty()) {
			return;  // keep unsaved edits of the same module
		}
		if (dirty_) {
			status_ = T("Save or revert the current file before opening another module.");
			statusError_ = true;
			return;
		}
		moduleId_ = a_moduleId;
		dir_ = dir;
		Rescan();
		LoadFile(dir_ / Core::Paths::Utf8ToWide(a_entry));
	}

	void ScriptEditor::Rescan()
	{
		files_.clear();
		std::error_code ec;
		auto it = std::filesystem::recursive_directory_iterator(dir_, std::filesystem::directory_options::skip_permission_denied, ec);
		for (; !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
			const auto& p = it->path();
			if (it->is_directory(ec)) {
				const auto name = p.filename().wstring();
				if (name == L"__pycache__" || (!name.empty() && name[0] == L'.') || it.depth() >= 2) {
					it.disable_recursion_pending();
				}
				continue;
			}
			if (IsEditable(p)) files_.push_back(p);
		}
		std::sort(files_.begin(), files_.end());
	}

	bool ScriptEditor::LoadFile(const std::filesystem::path& a_path)
	{
		std::error_code ec;
		const auto      size = std::filesystem::file_size(a_path, ec);
		if (ec || size > kMaxFileBytes) {
			status_ = ec ? std::string(T("Cannot open file")) : std::string(T("File is too large for the editor (2 MB max)"));
			statusError_ = true;
			return false;
		}
		std::ifstream in(a_path, std::ios::binary);
		if (!in) {
			status_ = T("Cannot open file");
			statusError_ = true;
			return false;
		}
		text_.assign(std::istreambuf_iterator<char>(in), {});
		current_ = a_path;
		dirty_ = false;
		focusText_ = true;
		status_.clear();
		statusError_ = false;
		return true;
	}

	bool ScriptEditor::Save()
	{
		if (current_.empty()) return false;
		std::error_code ec;
		auto            bak = current_;
		bak += L".bak";
		if (std::filesystem::exists(current_, ec)) {
			std::filesystem::copy_file(current_, bak, std::filesystem::copy_options::overwrite_existing, ec);
		}
		auto tmp = current_;
		tmp += L".tmp";
		{
			std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
			out.write(text_.data(), static_cast<std::streamsize>(text_.size()));
			if (!out) {
				status_ = T("Save failed: cannot write the file");
				statusError_ = true;
				return false;
			}
		}
		std::filesystem::rename(tmp, current_, ec);
		if (ec) {
			std::filesystem::remove(tmp, ec);
			status_ = T("Save failed: the file is locked");
			statusError_ = true;
			return false;
		}
		dirty_ = false;
		status_ = T("Saved. Hot reload applies it in a moment (backup: .bak).");
		statusError_ = false;
		logger::info("[UI::ScriptEditor] saved {}", Core::Paths::PathToUtf8(current_));
		return true;
	}

	void ScriptEditor::Draw(ImFont* a_monoFont)
	{
		if (!open_) return;
		ImGui::SetNextWindowSize(ImVec2(900.0f, 600.0f), ImGuiCond_FirstUseEver);
		const auto title = std::format("{} - {}{}###SPFScriptEditor", T("Script Editor"), moduleId_, dirty_ ? " *" : "");
		bool       keepOpen = true;
		if (!ImGui::Begin(title.c_str(), &keepOpen, ImGuiWindowFlags_MenuBar)) {
			ImGui::End();
			return;
		}

		const bool ctrlS = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
		                   ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S, false);
		if (ImGui::BeginMenuBar()) {
			if (ImGui::MenuItem(T("Save"), "Ctrl+S", false, dirty_) || (ctrlS && dirty_)) Save();
			if (ImGui::MenuItem(T("Revert"), nullptr, false, dirty_)) LoadFile(current_);
			if (ImGui::MenuItem(T("Reload module"))) {
				Engine::EventBridge::GetSingleton()->EmitSyntheticEvent("_spf_reload_module", "ui", nlohmann::json{ { "module_id", moduleId_ } });
			}
			if (ImGui::MenuItem(T("Refresh file list"))) Rescan();
			ImGui::EndMenuBar();
		}

		// File list
		ImGui::BeginChild("##files", ImVec2(190.0f, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX);
		for (const auto& f : files_) {
			std::error_code ec;
			const auto      rel = Core::Paths::PathToUtf8(std::filesystem::relative(f, dir_, ec));
			if (ImGui::Selectable(rel.c_str(), f == current_) && f != current_) {
				if (dirty_) {
					pendingSwitch_ = f;
				} else {
					LoadFile(f);
				}
			}
		}
		ImGui::EndChild();
		ImGui::SameLine();

		ImGui::BeginGroup();
		std::error_code ec;
		ImGui::TextDisabled("%s", Core::Paths::PathToUtf8(std::filesystem::relative(current_, dir_.parent_path(), ec)).c_str());
		for (const auto& mod : Runtime::RuntimeTelemetry::GetSingleton()->GetModules()) {
			if (mod.id == moduleId_ && !mod.lastError.empty()) {
				ImGui::PushTextWrapPos(0.0f);
				ImGui::TextColored(ImVec4(0.95f, 0.35f, 0.35f, 1.0f), "%s", mod.lastError.c_str());
				ImGui::PopTextWrapPos();
			}
		}
		const float statusH = ImGui::GetTextLineHeightWithSpacing() + 4.0f;
		if (a_monoFont) ImGui::PushFont(a_monoFont, 0.0f);
		if (focusText_) {
			ImGui::SetKeyboardFocusHere();
			focusText_ = false;
		}
		const ImGuiInputTextFlags flags = ImGuiInputTextFlags_AllowTabInput | ImGuiInputTextFlags_CallbackResize | ImGuiInputTextFlags_CallbackEdit;
		// ImGui's Esc reverts everything typed since the field was activated; keep the text instead.
		const bool  escape = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
		std::string beforeEscape;
		if (escape) beforeEscape = text_;
		if (ImGui::InputTextMultiline("##text", text_.data(), text_.capacity() + 1, ImVec2(-FLT_MIN, -statusH), flags, TextCallback, &text_)) {
			dirty_ = true;
		}
		if (escape && text_ != beforeEscape) {
			text_ = std::move(beforeEscape);
		}
		if (a_monoFont) ImGui::PopFont();
		const auto lines = 1 + std::count(text_.begin(), text_.end(), '\n');
		ImGui::Text("%s: %lld", T("Lines"), static_cast<long long>(lines));
		if (!status_.empty()) {
			ImGui::SameLine();
			ImGui::TextColored(statusError_ ? ImVec4(0.95f, 0.35f, 0.35f, 1.0f) : ImVec4(0.4f, 0.9f, 0.4f, 1.0f), "%s", status_.c_str());
		}
		ImGui::EndGroup();

		// Unsaved-changes guard for switching files or closing.
		if (!ImGui::IsPopupOpen("spf_unsaved") && (!pendingSwitch_.empty() || (!keepOpen && dirty_))) {
			ImGui::OpenPopup("spf_unsaved");
		}
		if (ImGui::BeginPopupModal("spf_unsaved", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
			ImGui::TextUnformatted(T("The file has unsaved changes."));
			auto finish = [&](bool a_save) {
				if (a_save) Save();
				dirty_ = false;
				if (!pendingSwitch_.empty()) {
					LoadFile(pendingSwitch_);
					pendingSwitch_.clear();
				} else {
					open_ = false;
				}
				ImGui::CloseCurrentPopup();
			};
			if (ImGui::Button(T("Save"))) finish(true);
			ImGui::SameLine();
			if (ImGui::Button(T("Discard"))) finish(false);
			ImGui::SameLine();
			if (ImGui::Button(T("Cancel"))) {
				pendingSwitch_.clear();
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		} else if (!keepOpen && !dirty_) {
			open_ = false;
		}
		ImGui::End();
	}
}
