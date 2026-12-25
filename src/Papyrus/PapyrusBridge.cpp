#include "Papyrus/PapyrusBridge.h"
#include "Papyrus/PythonCall.h"
#include "Core/Diagnostics.h"
#include "Core/StringUtils.h"
#include "Engine/EventBridge.h"
#include "Engine/GameThreadDispatcher.h"
#include "Engine/ObjectHandle.h"
#include "Persistence/StorageEngine.h"
#include "Runtime/PythonRuntime.h"

namespace SPF::Papyrus
{
	namespace
	{
		constexpr std::size_t kMaxMailboxChannels = 1024;
		constexpr std::size_t kMaxChunksPerChannel = 4096;
		std::mutex                                              g_mailboxMutex;
		std::unordered_map<std::string, std::vector<std::string>> g_mailboxes;

		// Results of calls issued from the Control Center (call ids prefixed with "ui:").
		std::mutex                       g_uiResultsMutex;
		std::deque<PapyrusBridge::UiCallResult> g_uiResults;

		void RecordUiResult(const std::string& a_callId, bool a_ok, std::string a_text)
		{
			if (!a_callId.starts_with("ui:")) return;
			std::scoped_lock lk(g_uiResultsMutex);
			g_uiResults.push_front(PapyrusBridge::UiCallResult{ a_callId, a_ok, std::move(a_text) });
			while (g_uiResults.size() > 32) g_uiResults.pop_back();
		}

		std::string Papyrus_GetVersion(RE::StaticFunctionTag*)
		{
			return std::string(SPF_VERSION_STRING);
		}

		bool Papyrus_IsRuntimeReady(RE::StaticFunctionTag*)
		{
			return Runtime::PythonRuntime::GetSingleton()->IsReady();
		}

		nlohmann::json ParseJsonPayloadOrRaw(const std::string& a_jsonPayload)
		{
			if (a_jsonPayload.empty()) {
				return nlohmann::json::object();
			}
			try {
				auto parsed = nlohmann::json::parse(a_jsonPayload);
				if (parsed.is_object()) {
					return parsed;
				}
				return nlohmann::json{ { "value", std::move(parsed) } };
			} catch (...) {
				return nlohmann::json{ { "raw", a_jsonPayload } };
			}
		}

		bool Papyrus_EmitEvent(RE::StaticFunctionTag*, std::string a_name, std::string a_jsonPayload)
		{
			if (a_name.empty()) return false;
			auto parsed = ParseJsonPayloadOrRaw(a_jsonPayload);
			Engine::EventBridge::GetSingleton()->EmitSyntheticEvent(a_name, "papyrus", std::move(parsed));
			return true;
		}

		bool Papyrus_EmitEventWithForm(
			RE::StaticFunctionTag*,
			std::string a_name,
			RE::TESForm* a_form,
			std::string  a_jsonPayload)
		{
			if (a_name.empty()) return false;
			auto parsed = ParseJsonPayloadOrRaw(a_jsonPayload);
			if (a_form) {
				const auto id = Engine::ObjectHandle::DescribeFormOnGameThread(a_form);
				parsed["form_id"] = id.formId;
				parsed["editor_id"] = id.editorId;
				parsed["name"] = id.name;
				parsed["form_type"] = id.formType;
				parsed["stable_key"] = Engine::ObjectHandle::MakeStableFormKey(a_form);
			} else {
				parsed["form_id"] = 0;
			}
			Engine::EventBridge::GetSingleton()->EmitSyntheticEvent(a_name, "papyrus", std::move(parsed));
			return true;
		}

		std::int32_t Papyrus_PushChunk(RE::StaticFunctionTag*, std::string a_channel, std::string a_chunk)
		{
			return PapyrusBridge::PushMailboxChunk(a_channel, std::move(a_chunk));
		}

		std::int32_t Papyrus_GetChunkCount(RE::StaticFunctionTag*, std::string a_channel)
		{
			if (a_channel.empty()) return 0;
			std::scoped_lock lk(g_mailboxMutex);
			const auto       it = g_mailboxes.find(a_channel);
			if (it == g_mailboxes.end()) return 0;
			return static_cast<std::int32_t>(it->second.size());
		}

		std::string Papyrus_GetChunk(RE::StaticFunctionTag*, std::string a_channel, std::int32_t a_index)
		{
			if (a_channel.empty() || a_index < 0) return {};
			std::scoped_lock lk(g_mailboxMutex);
			const auto       it = g_mailboxes.find(a_channel);
			if (it == g_mailboxes.end()) return {};
			const auto idx = static_cast<std::size_t>(a_index);
			if (idx >= it->second.size()) return {};
			return it->second[idx];
		}

		bool Papyrus_ClearChunks(RE::StaticFunctionTag*, std::string a_channel)
		{
			return PapyrusBridge::ClearMailboxChunks(a_channel);
		}

		std::string Papyrus_GetStorageString(
			RE::StaticFunctionTag*,
			std::string a_scope,
			std::string a_key,
			std::string a_default)
		{
			const auto val = Persistence::StorageEngine::GetSingleton()->GetJson(a_scope, a_key);
			if (!val.has_value()) return a_default;
			if (val->is_string()) return val->get<std::string>();
			return val->dump();
		}

		bool Papyrus_SetStorageString(
			RE::StaticFunctionTag*,
			std::string a_scope,
			std::string a_key,
			std::string a_value)
		{
			if (a_scope.empty() || a_key.empty()) return false;
			nlohmann::json j = a_value;
			if (!a_value.empty() && (a_value.front() == '{' || a_value.front() == '[')) {
				try {
					j = nlohmann::json::parse(a_value);
				} catch (...) {
					j = a_value;
				}
			}
			Persistence::StorageEngine::GetSingleton()->SetJson(a_scope, a_key, std::move(j));
			return true;
		}

		// NOTE: the well-known "128 element" limit only applies to Papyrus *source* array literals
		// (`new Int[N]`). Arrays created natively through the VM (as SKSE / PapyrusUtil do) may be
		// larger, so SPF only guards against pathological sizes here.
		constexpr std::uint32_t kMaxPapyrusArraySize = 32767;

		std::optional<RE::FormID> ExtractFormId(const nlohmann::json& a_item)
		{
			if (a_item.is_object() && a_item.contains("form_id")) {
				const auto& fidVal = a_item["form_id"];
				if (fidVal.is_number_unsigned()) {
					return fidVal.get<RE::FormID>();
				}
				if (fidVal.is_number_integer()) {
					const auto signedId = fidVal.get<std::int64_t>();
					if (signedId >= 0) {
						return static_cast<RE::FormID>(signedId);
					}
				}
			}
			return std::nullopt;
		}

		struct VmHandleRef
		{
			RE::VMHandle handle{ 0 };
			std::string  className{ "Form" };
		};

		std::optional<VmHandleRef> ExtractVmHandle(const nlohmann::json& a_item)
		{
			if (!a_item.is_object() || !a_item.contains("vm_handle")) {
				return std::nullopt;
			}
			const auto& hv = a_item["vm_handle"];
			if (!hv.is_number_unsigned() && (!hv.is_number_integer() || hv.get<std::int64_t>() <= 0)) {
				return std::nullopt;
			}
			VmHandleRef ref;
			ref.handle = hv.is_number_unsigned()
				? hv.get<RE::VMHandle>()
				: static_cast<RE::VMHandle>(hv.get<std::int64_t>());
			if (ref.handle == 0) {
				return std::nullopt;
			}
			if (a_item.contains("class_name") && a_item["class_name"].is_string()) {
				ref.className = a_item["class_name"].get<std::string>();
			} else if (a_item.contains("type") && a_item["type"].is_string()) {
				ref.className = a_item["type"].get<std::string>();
			}
			if (ref.className.empty()) {
				ref.className = "Form";
			}
			return ref;
		}

		void PackFormVariable(RE::BSScript::Variable& a_dst, RE::FormID a_fid)
		{
			auto* form = a_fid != 0 ? RE::TESForm::LookupByID(a_fid) : nullptr;
			if (!form) {
				a_dst.SetNone();
				return;
			}
			RE::BSScript::PackHandle(&a_dst, form, static_cast<RE::VMTypeID>(form->GetFormType()));
			if (a_dst.IsNoneObject()) {
				RE::BSScript::PackHandle(&a_dst, form, static_cast<RE::VMTypeID>(RE::FormType::None));
			}
		}

		bool PackVmHandleVariable(RE::BSScript::Variable& a_dst, const VmHandleRef& a_ref)
		{
			a_dst.SetNone();
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			if (!vm || !policy || a_ref.handle == policy->EmptyHandle() ||
				!policy->IsHandleObjectAvailable(a_ref.handle)) {
				return false;
			}
			RE::BSTSmartPointer<RE::BSScript::Object> obj;
			if (vm->FindBoundObject(a_ref.handle, a_ref.className.c_str(), obj) && obj) {
				a_dst.SetObject(std::move(obj));
				return true;
			}
			return false;
		}

		bool PackArrayVariable(RE::BSScript::Variable& a_dst, const nlohmann::json& a_item)
		{
			a_dst.SetNone();
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) {
				logger::warn("[Papyrus] VirtualMachine unavailable while packing array argument.");
				return false;
			}

			enum class ElementKind
			{
				kNone,
				kBool,
				kInt,
				kFloat,
				kString,
				kObject
			};

			ElementKind           kind = ElementKind::kNone;
			std::string           objectClassName = "Form";
			const nlohmann::json* valuesPtr = nullptr;

			if (a_item.is_object() &&
				a_item.contains("array_type") && a_item["array_type"].is_string() &&
				a_item.contains("values") && a_item["values"].is_array()) {
				valuesPtr = &a_item["values"];
				auto typeSpec = std::string(Core::TrimAscii(a_item["array_type"].get<std::string>()));
				if (typeSpec.size() >= 2 && typeSpec.ends_with("[]")) {
					typeSpec.resize(typeSpec.size() - 2);
				}
				const auto lowered = Core::ToLowerAscii(typeSpec);
				if (lowered == "bool") {
					kind = ElementKind::kBool;
				} else if (lowered == "int") {
					kind = ElementKind::kInt;
				} else if (lowered == "float") {
					kind = ElementKind::kFloat;
				} else if (lowered == "string") {
					kind = ElementKind::kString;
				} else if (!typeSpec.empty()) {
					kind = ElementKind::kObject;
					objectClassName = std::move(typeSpec);
				}
			} else if (a_item.is_array()) {
				valuesPtr = &a_item;
				if (a_item.empty()) {
					kind = ElementKind::kInt;
				} else {
					bool hasFormObj = false;
					bool allBool = true;
					bool allInt = true;
					bool allNum = true;
					bool anyFloat = false;
					bool allStr = true;
					bool validFormSet = true;

					for (const auto& elem : a_item) {
						if (ExtractFormId(elem).has_value()) {
							hasFormObj = true;
							allBool = allInt = allNum = allStr = false;
							continue;
						}
						if (elem.is_null()) {
							allBool = allInt = allNum = allStr = false;
							continue;
						}
						validFormSet = false;
						if (!elem.is_boolean()) allBool = false;
						if (elem.is_boolean() || !elem.is_number_integer()) allInt = false;
						if (elem.is_boolean() || !elem.is_number()) allNum = false;
						if (!elem.is_boolean() && elem.is_number_float()) anyFloat = true;
						if (!elem.is_string()) allStr = false;
					}

					if (hasFormObj && validFormSet) {
						kind = ElementKind::kObject;
						objectClassName = "Form";
					} else if (allBool) {
						kind = ElementKind::kBool;
					} else if (allInt) {
						kind = ElementKind::kInt;
					} else if (allNum && anyFloat) {
						kind = ElementKind::kFloat;
					} else if (allStr) {
						kind = ElementKind::kString;
					}
				}
			}

			if (!valuesPtr || kind == ElementKind::kNone) {
				logger::warn("[Papyrus] Could not infer Papyrus array type for JSON argument: {}", a_item.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
				return false;
			}

			const auto& values = *valuesPtr;
			if (values.size() > kMaxPapyrusArraySize) {
				logger::warn(
					"[Papyrus] Array argument size {} exceeds Skyrim Papyrus VM limit ({}).",
					values.size(),
					kMaxPapyrusArraySize);
				return false;
			}

			RE::BSScript::TypeInfo                            elemTypeInfo;
			RE::VMTypeID                                      elemVmTypeId = 0;
			RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> elemClassPtr;

			switch (kind) {
			case ElementKind::kBool:
				elemTypeInfo = RE::BSScript::TypeInfo(RE::BSScript::TypeInfo::RawType::kBool);
				break;
			case ElementKind::kInt:
				elemTypeInfo = RE::BSScript::TypeInfo(RE::BSScript::TypeInfo::RawType::kInt);
				break;
			case ElementKind::kFloat:
				elemTypeInfo = RE::BSScript::TypeInfo(RE::BSScript::TypeInfo::RawType::kFloat);
				break;
			case ElementKind::kString:
				elemTypeInfo = RE::BSScript::TypeInfo(RE::BSScript::TypeInfo::RawType::kString);
				break;
			case ElementKind::kObject:
			{
				const RE::BSFixedString classFs(objectClassName);
				if (!vm->GetScriptObjectType1(classFs, elemClassPtr) || !elemClassPtr ||
					!vm->GetTypeIDForScriptObject(classFs, elemVmTypeId)) {
					logger::warn("[Papyrus] Unknown Papyrus object array element type '{}'.", objectClassName);
					return false;
				}
				elemTypeInfo = RE::BSScript::TypeInfo(elemClassPtr->GetRawType());
				break;
			}
			default:
				return false;
			}

			RE::BSTSmartPointer<RE::BSScript::Array> arr;
			if (!vm->CreateArray1(elemTypeInfo, static_cast<std::uint32_t>(values.size()), arr) || !arr) {
				logger::warn("[Papyrus] CreateArray1 failed for '{}' array (len={}).", elemTypeInfo.TypeAsString(), values.size());
				return false;
			}

			auto* policy = vm->GetObjectHandlePolicy();
			for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(values.size()); ++i) {
				const auto& elem = values[i];
				auto&       slot = (*arr)[i];

				switch (kind) {
				case ElementKind::kBool:
					slot.SetBool(elem.is_boolean() ? elem.get<bool>() : (elem.is_number() ? elem.get<double>() != 0.0 : false));
					break;
				case ElementKind::kInt:
					slot.SetSInt(elem.is_number_integer()
									 ? static_cast<std::int32_t>(elem.get<std::int64_t>())
									 : (elem.is_boolean() ? (elem.get<bool>() ? 1 : 0) : 0));
					break;
				case ElementKind::kFloat:
					slot.SetFloat(elem.is_number() ? static_cast<float>(elem.get<double>()) : 0.0f);
					break;
				case ElementKind::kString:
					slot.SetString(elem.is_string() ? elem.get<std::string>() : (elem.is_null() ? "" : elem.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace)));
					break;
				case ElementKind::kObject:
				{
					RE::FormID fid = 0;
					if (const auto extracted = ExtractFormId(elem); extracted.has_value()) {
						fid = *extracted;
					} else if (elem.is_number_unsigned()) {
						fid = elem.get<RE::FormID>();
					} else if (elem.is_number_integer() && elem.get<std::int64_t>() > 0) {
						fid = static_cast<RE::FormID>(elem.get<std::int64_t>());
					}

					auto* form = (fid != 0) ? RE::TESForm::LookupByID(fid) : nullptr;
					bool  packed = false;
					if (form && policy) {
						const auto h = policy->GetHandleForObject(form->GetFormType(), form);
						if (h != policy->EmptyHandle() &&
							policy->HandleIsType(elemVmTypeId, h) &&
							policy->IsHandleObjectAvailable(h)) {
							RE::BSScript::PackHandle(&slot, form, elemVmTypeId);
							packed = !slot.IsNoneObject();
						}
					}
					if (!packed) {
						slot = RE::BSScript::Variable(elemTypeInfo);
					}
					break;
				}
				default:
					break;
				}
			}

			a_dst.SetArray(std::move(arr));
			return true;
		}

		nlohmann::json UnpackVariableToJson(
			const RE::BSScript::Variable&        a_var,
			RE::BSScript::IObjectHandlePolicy*   a_policy,
			int                                  a_depth = 0)
		{
			if (a_depth > 3) {
				return nullptr;
			}
			if (a_var.IsNoneObject() || a_var.IsNoneArray()) {
				return nullptr;
			}
			if (a_var.IsBool()) {
				return a_var.GetBool();
			}
			if (a_var.IsInt()) {
				return a_var.GetSInt();
			}
			if (a_var.IsFloat()) {
				return a_var.GetFloat();
			}
			if (a_var.IsString()) {
				return std::string(a_var.GetString());
			}
			if (a_var.IsObject()) {
				const auto obj = a_var.GetObject();
				if (!obj) {
					return nullptr;
				}
				const auto     handle = obj->GetHandle();
				nlohmann::json out{ { "vm_handle", handle } };
				if (const auto* typeInfo = obj->GetTypeInfo(); typeInfo) {
					out["type"] = typeInfo->GetName();
				}
				const auto formVmType = static_cast<RE::VMTypeID>(RE::FormType::None);
				if (a_policy &&
					a_policy->HandleIsType(formVmType, handle) &&
					a_policy->IsHandleObjectAvailable(handle)) {
					if (auto* form = static_cast<RE::TESForm*>(a_policy->GetObjectForHandle(formVmType, handle)); form) {
						out["form_id"] = form->GetFormID();
					}
				}
				return out;
			}
			if (a_var.IsArray()) {
				const auto arr = a_var.GetArray();
				if (!arr) {
					return nlohmann::json::array();
				}
				nlohmann::json out = nlohmann::json::array();
				RE::BSSpinLockGuard lk(arr->getLock());
				for (RE::BSScript::Array::size_type i = 0; i < arr->size(); ++i) {
					out.push_back(UnpackVariableToJson((*arr)[i], a_policy, a_depth + 1));
				}
				return out;
			}
			return nullptr;
		}


		// ---------------------------------------------------------------------------------
		// VM type introspection + signature-aware argument coercion
		// ---------------------------------------------------------------------------------
		std::string TypeInfoToString(const RE::BSScript::TypeInfo& a_type)
		{
			if (a_type.IsObject()) {
				if (const auto* ti = a_type.GetTypeInfo(); ti) {
					return ti->GetName();
				}
				return "Form";
			}
			if (a_type.IsObjectArray()) {
				const auto elem = a_type.GetElementTypeOfArray();
				if (const auto* ti = elem.GetTypeInfo(); ti) {
					return std::string(ti->GetName()) + "[]";
				}
				return "Form[]";
			}
			return a_type.TypeAsString();
		}

		nlohmann::json FunctionToJson(const RE::BSScript::IFunction& a_fn)
		{
			nlohmann::json params = nlohmann::json::array();
			const auto     count = a_fn.GetParamCount();
			for (std::uint32_t i = 0; i < count; ++i) {
				RE::BSFixedString      pname;
				RE::BSScript::TypeInfo ptype;
				a_fn.GetParam(i, pname, ptype);
				params.push_back({ { "name", std::string(pname.c_str()) }, { "type", TypeInfoToString(ptype) } });
			}
			return nlohmann::json{
				{ "name", std::string(a_fn.GetName().c_str()) },
				{ "return_type", TypeInfoToString(a_fn.GetReturnType()) },
				{ "is_native", a_fn.GetIsNative() },
				{ "is_static", a_fn.GetIsStatic() },
				{ "params", std::move(params) }
			};
		}

		RE::BSTSmartPointer<RE::BSScript::IFunction> FindFunction(
			RE::BSScript::Internal::VirtualMachine* a_vm,
			std::string_view                        a_className,
			std::string_view                        a_funcName,
			bool                                    a_static)
		{
			if (!a_vm || a_className.empty() || a_funcName.empty()) {
				return {};
			}
			RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> typeInfo;
			if (!a_vm->GetScriptObjectType1(RE::BSFixedString(a_className), typeInfo) || !typeInfo) {
				return {};
			}
			const auto matches = [&](const RE::BSTSmartPointer<RE::BSScript::IFunction>& a_f) {
				return a_f && Core::ToLowerAscii(a_f->GetName().c_str()) == Core::ToLowerAscii(a_funcName);
			};
			for (auto* cur = typeInfo.get(); cur; cur = cur->GetParent()) {
				if (a_static) {
					const auto* it = cur->GetGlobalFuncIter();
					for (std::uint32_t i = 0; it && i < cur->GetNumGlobalFuncs(); ++i) {
						if (matches(it[i].func)) return it[i].func;
					}
					break;  // global functions are not inherited
				}
				const auto* it = cur->GetMemberFuncIter();
				for (std::uint32_t i = 0; it && i < cur->GetNumMemberFuncs(); ++i) {
					if (matches(it[i].func)) return it[i].func;
				}
			}
			return {};
		}

		nlohmann::json CoerceArgToType(const nlohmann::json& a_arg, const RE::BSScript::TypeInfo& a_type)
		{
			if (a_arg.is_null()) {
				return a_arg;
			}
			if (a_type.IsFloat()) {
				if (a_arg.is_number()) return a_arg.get<double>() + 0.0;
				if (a_arg.is_boolean()) return a_arg.get<bool>() ? 1.0 : 0.0;
				return a_arg;
			}
			if (a_type.IsInt()) {
				if (a_arg.is_number_float()) return static_cast<std::int64_t>(a_arg.get<double>());
				if (a_arg.is_boolean()) return a_arg.get<bool>() ? 1 : 0;
				return a_arg;
			}
			if (a_type.IsBool()) {
				if (a_arg.is_number()) return a_arg.get<double>() != 0.0;
				if (a_arg.is_string()) return !a_arg.get<std::string>().empty();
				return a_arg;
			}
			if (a_type.IsString()) {
				if (a_arg.is_string()) return a_arg;
				return a_arg.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
			}
			if (a_type.IsObject()) {
				// Plain integers for object params are FormIDs; 0 means None (optional Form/Actor).
				if (a_arg.is_number_integer() && a_arg.get<std::int64_t>() == 0) {
					return nullptr;
				}
				if (a_arg.is_number_unsigned() || (a_arg.is_number_integer() && a_arg.get<std::int64_t>() > 0)) {
					return nlohmann::json{ { "form_id", a_arg.get<std::int64_t>() } };
				}
				return a_arg;
			}
			if (a_type.IsArray() && a_arg.is_array()) {
				const auto elem = a_type.GetElementTypeOfArray();
				nlohmann::json values = nlohmann::json::array();
				for (const auto& v : a_arg) {
					values.push_back(CoerceArgToType(v, elem));
				}
				return nlohmann::json{ { "array_type", TypeInfoToString(elem) }, { "values", std::move(values) } };
			}
			return a_arg;
		}

		// Returns coerced args; an error string is written when the arity does not match.
		nlohmann::json CoerceArgsForFunction(
			const nlohmann::json&            a_args,
			const RE::BSScript::IFunction*   a_fn,
			std::string&                     a_errorOut)
		{
			if (!a_fn || !a_args.is_array()) {
				return a_args;
			}
			const auto count = a_fn->GetParamCount();
			if (a_args.size() != count) {
				a_errorOut = std::format(
					"'{}.{}' expects {} argument(s) but {} were given (Papyrus default values are not "
					"available at runtime; pass every argument explicitly)",
					a_fn->GetObjectTypeName().c_str(), a_fn->GetName().c_str(), count, a_args.size());
				return a_args;
			}
			nlohmann::json out = nlohmann::json::array();
			for (std::uint32_t i = 0; i < count; ++i) {
				RE::BSFixedString      pname;
				RE::BSScript::TypeInfo ptype;
				a_fn->GetParam(i, pname, ptype);
				out.push_back(CoerceArgToType(a_args[i], ptype));
			}
			return out;
		}

		bool PackSingleVariable(RE::BSScript::Variable& a_dst, const nlohmann::json& a_item)
		{
			if (a_item.is_boolean()) {
				a_dst.SetBool(a_item.get<bool>());
				return true;
			}
			if (a_item.is_number_integer()) {
				a_dst.SetSInt(static_cast<std::int32_t>(a_item.get<std::int64_t>()));
				return true;
			}
			if (a_item.is_number_float()) {
				a_dst.SetFloat(static_cast<float>(a_item.get<double>()));
				return true;
			}
			if (a_item.is_string()) {
				a_dst.SetString(a_item.get<std::string>());
				return true;
			}
			if (const auto vmRef = ExtractVmHandle(a_item); vmRef.has_value()) {
				return PackVmHandleVariable(a_dst, *vmRef);
			}
			if (const auto fid = ExtractFormId(a_item); fid.has_value()) {
				PackFormVariable(a_dst, *fid);
				return true;
			}
			if (a_item.is_array() ||
				(a_item.is_object() && a_item.contains("array_type") && a_item.contains("values"))) {
				return PackArrayVariable(a_dst, a_item);
			}
			a_dst.SetNone();
			return a_item.is_null();
		}

		class JsonFunctionArguments final : public RE::BSScript::IFunctionArguments
		{
		public:
			explicit JsonFunctionArguments(nlohmann::json a_args) :
				args_(std::move(a_args)) {}

			bool operator()(RE::BSScrapArray<RE::BSScript::Variable>& a_dst) const override
			{
				a_dst.clear();
				if (!args_.is_array()) {
					return true;
				}
				a_dst.resize(static_cast<std::uint32_t>(args_.size()));
				for (std::size_t i = 0; i < args_.size(); ++i) {
					if (!PackSingleVariable(a_dst[static_cast<std::uint32_t>(i)], args_[i])) {
						logger::warn("[Papyrus] Event argument #{} could not be packed; sent as None.", i);
					}
				}
				return true;
			}

		private:
			nlohmann::json args_;
		};

		class SpfStackCallbackFunctor final : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			explicit SpfStackCallbackFunctor(std::string a_callId) :
				callId_(std::move(a_callId)) {}

			void operator()(RE::BSScript::Variable a_result) override
			{
				auto*          vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
				auto*          policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
				nlohmann::json val = UnpackVariableToJson(a_result, policy, 0);
				RecordUiResult(callId_, true, val.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
				Engine::EventBridge::GetSingleton()->EmitSyntheticEvent(
					"papyrus_call_result",
					"papyrus",
					nlohmann::json{
						{ "call_id", callId_ },
						{ "ok", true },
						{ "value", std::move(val) }
					});
			}

			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::string callId_;
		};

		void EmitCallFailure(const std::string& a_callId, const std::string& a_error)
		{
			if (a_callId.empty()) return;
			RecordUiResult(a_callId, false, a_error);
			Engine::EventBridge::GetSingleton()->EmitSyntheticEvent(
				"papyrus_call_result",
				"papyrus",
				nlohmann::json{
					{ "call_id", a_callId },
					{ "ok", false },
					{ "error", a_error }
				});
		}

		nlohmann::json ParseArgsArray(const std::string& a_argsJson)
		{
			if (a_argsJson.empty()) {
				return nlohmann::json::array();
			}
			try {
				auto parsed = nlohmann::json::parse(a_argsJson);
				if (parsed.is_array()) {
					return parsed;
				}
			} catch (...) {
			}
			return nlohmann::json::array();
		}
	}

	bool PapyrusBridge::RegisterNativeFunctions(RE::BSScript::IVirtualMachine* a_vm)
	{
		if (!a_vm) return false;
		a_vm->RegisterFunction("GetVersion", "SPF_Bridge", Papyrus_GetVersion);
		a_vm->RegisterFunction("IsRuntimeReady", "SPF_Bridge", Papyrus_IsRuntimeReady);
		a_vm->RegisterFunction("EmitEvent", "SPF_Bridge", Papyrus_EmitEvent);
		a_vm->RegisterFunction("EmitEventWithForm", "SPF_Bridge", Papyrus_EmitEventWithForm);
		a_vm->RegisterFunction("GetStorageString", "SPF_Bridge", Papyrus_GetStorageString);
		a_vm->RegisterFunction("SetStorageString", "SPF_Bridge", Papyrus_SetStorageString);
		a_vm->RegisterFunction("PushChunk", "SPF_Bridge", Papyrus_PushChunk);
		a_vm->RegisterFunction("GetChunkCount", "SPF_Bridge", Papyrus_GetChunkCount);
		a_vm->RegisterFunction("GetChunk", "SPF_Bridge", Papyrus_GetChunk);
		a_vm->RegisterFunction("ClearChunks", "SPF_Bridge", Papyrus_ClearChunks);
		logger::info("[Papyrus] Registered 10 SPF_Bridge native functions.");
		PythonCall::Register(a_vm);
		return true;
	}

	bool PapyrusBridge::DispatchStaticCall(std::string a_scriptName, std::string a_funcName)
	{
		return DispatchStaticCallEx(std::move(a_scriptName), std::move(a_funcName), "[]", "");
	}

	bool PapyrusBridge::DispatchStaticCallEx(
		std::string a_scriptName,
		std::string a_funcName,
		std::string a_argsJson,
		std::string a_callId)
	{
		if (a_scriptName.empty() || a_funcName.empty()) return false;
		auto argsArr = ParseArgsArray(a_argsJson);

		return Engine::GameThreadDispatcher::GetSingleton()->PostMutation(
			"PapyrusDispatchStaticEx",
			[script = std::move(a_scriptName),
			 fn = std::move(a_funcName),
			 argsArr = std::move(argsArr),
			 callId = std::move(a_callId)]() mutable {
				auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
				if (!vm) {
					Core::Diagnostics::GetSingleton()->Record("warn", "Papyrus", "VirtualMachine singleton unavailable.");
					EmitCallFailure(callId, "VirtualMachine unavailable");
					return;
				}
				std::string coerceError;
				// GetScriptObjectType1 loads + links the .pex on demand. The VM must not be asked for a
				// global function the script does not have: it reads through a null pointer (CTD).
				if (const auto fnInfo = FindFunction(vm, script, fn, true); fnInfo) {
					argsArr = CoerceArgsForFunction(argsArr, fnInfo.get(), coerceError);
				} else {
					coerceError = std::format("'{}' has no global function '{}'", script, fn);
				}
				if (!coerceError.empty()) {
					Core::Diagnostics::GetSingleton()->Record("warn", "Papyrus", coerceError);
					EmitCallFailure(callId, coerceError);
					return;
				}
				JsonFunctionArguments                                    args(std::move(argsArr));
				RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
				if (!callId.empty()) {
					callback = RE::make_smart<SpfStackCallbackFunctor>(callId);
				}
				if (!vm->DispatchStaticCall(script, fn, &args, callback)) {
					const auto err = std::format("DispatchStaticCall failed for '{}.{}'", script, fn);
					Core::Diagnostics::GetSingleton()->Record("warn", "Papyrus", err);
					EmitCallFailure(callId, err);
				}
			});
	}

	namespace
	{
		RE::VMHandle ResolveTargetHandle(
			RE::BSScript::Internal::VirtualMachine* a_vm,
			RE::FormID                                a_formId,
			RE::VMHandle                              a_handle,
			RE::TESForm**                             a_outForm = nullptr)
		{
			if (a_outForm) {
				*a_outForm = nullptr;
			}
			auto* policy = a_vm ? a_vm->GetObjectHandlePolicy() : nullptr;
			if (!a_vm || !policy) {
				return 0;
			}
			if (a_handle != 0) {
				if (a_handle != policy->EmptyHandle() && policy->IsHandleObjectAvailable(a_handle)) {
					return a_handle;
				}
				return 0;
			}
			if (a_formId == 0) {
				return 0;
			}
			auto* form = RE::TESForm::LookupByID(a_formId);
			if (!form) {
				return 0;
			}
			const auto handle = policy->GetHandleForObject(form->GetFormType(), form);
			if (handle == policy->EmptyHandle() || !policy->IsHandleObjectAvailable(handle)) {
				return 0;
			}
			if (a_outForm) {
				*a_outForm = form;
			}
			return handle;
		}

		void DispatchMethodOnHandle(
			RE::BSScript::Internal::VirtualMachine* a_vm,
			RE::VMHandle                              a_handle,
			RE::TESForm*                              a_optionalForm,
			std::string_view                          a_targetLabel,
			const std::string&                        a_script,
			const std::string&                        a_fn,
			nlohmann::json                            a_argsArr,
			const std::string&                        a_callId)
		{
			auto* policy = a_vm ? a_vm->GetObjectHandlePolicy() : nullptr;
			if (!a_vm || !policy || a_handle == 0 || a_handle == policy->EmptyHandle() ||
				!policy->IsHandleObjectAvailable(a_handle)) {
				EmitCallFailure(a_callId, "Target has no active VM handle");
				return;
			}

			if (const auto fnInfo = FindFunction(a_vm, a_script, a_fn, false); fnInfo) {
				std::string coerceError;
				a_argsArr = CoerceArgsForFunction(a_argsArr, fnInfo.get(), coerceError);
				if (!coerceError.empty()) {
					Core::Diagnostics::GetSingleton()->Record("warn", "Papyrus", coerceError);
					EmitCallFailure(a_callId, coerceError);
					return;
				}
			} else if (RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> type;
				a_vm->GetScriptObjectType1(RE::BSFixedString(a_script), type) && type) {
				const auto err = std::format("'{}' has no function '{}'", a_script, a_fn);
				Core::Diagnostics::GetSingleton()->Record("warn", "Papyrus", err);
				EmitCallFailure(a_callId, err);
				return;
			}

			JsonFunctionArguments                                    args(std::move(a_argsArr));
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
			if (!a_callId.empty()) {
				callback = RE::make_smart<SpfStackCallbackFunctor>(a_callId);
			}

			const RE::BSFixedString scriptFs(a_script);
			const RE::BSFixedString fnFs(a_fn);
			bool                    dispatched = a_vm->DispatchMethodCall2(a_handle, scriptFs, fnFs, &args, callback);

			if (!dispatched) {
				RE::BSTSmartPointer<RE::BSScript::Object> boundObj;
				if (a_vm->FindBoundObject(a_handle, scriptFs.c_str(), boundObj) && boundObj) {
					dispatched = a_vm->DispatchMethodCall1(boundObj, fnFs, &args, callback);
				} else {
					RE::VMTypeID scriptTypeId = 0;
					if (a_vm->GetTypeIDForScriptObject(scriptFs, scriptTypeId) &&
						policy->HandleIsType(scriptTypeId, a_handle)) {
						RE::BSFixedString bindClass = scriptFs;
						if (a_optionalForm) {
							RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> nativeType;
							if (a_vm->GetScriptObjectType(
									static_cast<RE::VMTypeID>(a_optionalForm->GetFormType()), nativeType) &&
								nativeType) {
								for (const auto* cur = nativeType.get(); cur; cur = cur->GetParent()) {
									if (cur->name == scriptFs) {
										bindClass = nativeType->name;
										break;
									}
								}
							}
						}

						if (!a_vm->FindBoundObject(a_handle, bindClass.c_str(), boundObj) || !boundObj) {
							if (a_vm->CreateObject2(bindClass, boundObj) && boundObj) {
								if (auto* bindPolicy = a_vm->GetObjectBindPolicy(); bindPolicy) {
									bindPolicy->BindObject(boundObj, a_handle);
								} else {
									a_vm->BindObject(boundObj, a_handle, false);
								}
							} else {
								boundObj.reset();
							}
						}
						if (boundObj) {
							dispatched = a_vm->DispatchMethodCall1(boundObj, fnFs, &args, callback);
						}
					}
				}
			}

			if (!dispatched) {
				const auto err = std::format(
					"DispatchMethodCall failed for {} '{}.{}'",
					a_targetLabel,
					a_script,
					a_fn);
				Core::Diagnostics::GetSingleton()->Record("warn", "Papyrus", err);
				EmitCallFailure(a_callId, err);
			}
		}
	}

	bool PapyrusBridge::DispatchMethodCall(
		RE::FormID  a_formId,
		std::string a_scriptName,
		std::string a_funcName,
		std::string a_argsJson,
		std::string a_callId)
	{
		if (a_formId == 0 || a_scriptName.empty() || a_funcName.empty()) return false;
		auto argsArr = ParseArgsArray(a_argsJson);

		return Engine::GameThreadDispatcher::GetSingleton()->PostMutation(
			"PapyrusDispatchMethod",
			[a_formId,
			 script = std::move(a_scriptName),
			 fn = std::move(a_funcName),
			 argsArr = std::move(argsArr),
			 callId = std::move(a_callId)]() mutable {
				auto*        vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
				RE::TESForm* form = nullptr;
				const auto   handle = ResolveTargetHandle(vm, a_formId, 0, &form);
				if (!vm || !form || handle == 0) {
					EmitCallFailure(callId, "VM, target form, or VM handle unavailable");
					return;
				}
				const auto label = std::format("0x{:X}", a_formId);
				DispatchMethodOnHandle(vm, handle, form, label, script, fn, std::move(argsArr), callId);
			});
	}

	bool PapyrusBridge::DispatchMethodCallByHandle(
		RE::VMHandle a_handle,
		std::string  a_scriptName,
		std::string  a_funcName,
		std::string  a_argsJson,
		std::string  a_callId)
	{
		if (a_handle == 0 || a_scriptName.empty() || a_funcName.empty()) return false;
		auto argsArr = ParseArgsArray(a_argsJson);

		return Engine::GameThreadDispatcher::GetSingleton()->PostMutation(
			"PapyrusDispatchMethodHandle",
			[a_handle,
			 script = std::move(a_scriptName),
			 fn = std::move(a_funcName),
			 argsArr = std::move(argsArr),
			 callId = std::move(a_callId)]() mutable {
				auto*      vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
				const auto handle = ResolveTargetHandle(vm, 0, a_handle);
				if (!vm || handle == 0) {
					EmitCallFailure(callId, "VM or vm_handle unavailable");
					return;
				}
				const auto label = std::format("handle:0x{:X}", a_handle);
				DispatchMethodOnHandle(vm, handle, nullptr, label, script, fn, std::move(argsArr), callId);
			});
	}

	void PapyrusBridge::DispatchMethodOnGameThreadHandle(
		RE::VMHandle     a_handle,
		std::string_view a_scriptName,
		std::string_view a_funcName,
		std::string_view a_argsJson,
		std::string_view a_callId)
	{
		if (a_handle == 0 || a_scriptName.empty() || a_funcName.empty()) return;
		auto*      vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		const auto handle = ResolveTargetHandle(vm, 0, a_handle);
		if (!vm || handle == 0) {
			return;
		}
		auto       argsArr = ParseArgsArray(std::string(a_argsJson));
		const auto label = std::format("handle:0x{:X}", a_handle);
		DispatchMethodOnHandle(
			vm,
			handle,
			nullptr,
			label,
			std::string(a_scriptName),
			std::string(a_funcName),
			std::move(argsArr),
			std::string(a_callId));
	}

	std::optional<std::string> PapyrusBridge::GetPropertyJson(
		RE::FormID   a_formId,
		RE::VMHandle a_handle,
		std::string  a_scriptName,
		std::string  a_propName)
	{
		if ((a_formId == 0 && a_handle == 0) || a_scriptName.empty() || a_propName.empty()) {
			return std::nullopt;
		}
		struct PropertyQueryResult
		{
			bool        found{ false };
			std::string jsonStr{ "null" };
		};
		const auto res = Engine::GameThreadDispatcher::GetSingleton()->RunSyncQuery<PropertyQueryResult>(
			"PapyrusGetProperty",
			[a_formId,
			 a_handle,
			 script = std::move(a_scriptName),
			 prop = std::move(a_propName)]() -> PropertyQueryResult {
				PropertyQueryResult out;
				auto*               vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
				const auto          handle = ResolveTargetHandle(vm, a_formId, a_handle);
				if (!vm || handle == 0) {
					return out;
				}
				RE::BSTSmartPointer<RE::BSScript::Object> boundObj;
				if (!vm->FindBoundObject(handle, script.c_str(), boundObj) || !boundObj) {
					return out;
				}
				RE::BSScript::Variable val;
				if (!vm->GetPropertyValue(boundObj, prop.c_str(), val)) {
					if (const auto* propVar = boundObj->GetProperty(RE::BSFixedString(prop)); propVar) {
						val = *propVar;
					} else {
						return out;
					}
				}
				out.found = true;
				out.jsonStr = UnpackVariableToJson(val, vm->GetObjectHandlePolicy(), 0).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
				return out;
			});
		if (!res || !res->found) {
			return std::nullopt;
		}
		return res->jsonStr;
	}

	bool PapyrusBridge::SetPropertyJson(
		RE::FormID   a_formId,
		RE::VMHandle a_handle,
		std::string  a_scriptName,
		std::string  a_propName,
		std::string  a_valueJson)
	{
		if ((a_formId == 0 && a_handle == 0) || a_scriptName.empty() || a_propName.empty()) {
			return false;
		}
		nlohmann::json parsed;
		try {
			parsed = a_valueJson.empty() ? nlohmann::json(nullptr) : nlohmann::json::parse(a_valueJson);
		} catch (...) {
			return false;
		}

		return Engine::GameThreadDispatcher::GetSingleton()->PostMutation(
			"PapyrusSetProperty",
			[a_formId,
			 a_handle,
			 script = std::move(a_scriptName),
			 prop = std::move(a_propName),
			 parsed = std::move(parsed)]() {
				auto*      vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
				const auto handle = ResolveTargetHandle(vm, a_formId, a_handle);
				if (!vm || handle == 0) {
					Core::Diagnostics::GetSingleton()->Record("warn", "Papyrus", "SetProperty: target handle unavailable.");
					return;
				}
				RE::BSTSmartPointer<RE::BSScript::Object> boundObj;
				if (!vm->FindBoundObject(handle, script.c_str(), boundObj) || !boundObj) {
					Core::Diagnostics::GetSingleton()->Record(
						"warn",
						"Papyrus",
						std::format("SetProperty: script '{}' not bound on handle 0x{:X}.", script, handle));
					return;
				}
				// Coerce to the declared property type like method arguments (FormID int -> Form,
				// int -> Float, [ids] -> Form[]); unknown (inherited) properties pass through as-is.
				nlohmann::json value = parsed;
				if (const auto* type = boundObj->GetTypeInfo(); type) {
					if (const auto* it = type->GetPropertyIter(); it) {
						const RE::BSFixedString wanted(prop);
						for (std::uint32_t i = 0; i < type->GetNumProperties(); ++i) {
							if (it[i].name == wanted) {
								value = CoerceArgToType(parsed, it[i].info.type);
								break;
							}
						}
					}
				}
				RE::BSScript::Variable packed;
				if (!PackSingleVariable(packed, value) || !vm->SetPropertyValue(boundObj, prop.c_str(), packed)) {
					Core::Diagnostics::GetSingleton()->Record(
						"warn",
						"Papyrus",
						std::format("SetProperty failed for '{}.{}'", script, prop));
				}
			});
	}

	std::string PapyrusBridge::DescribeScriptOnGameThread(std::string_view a_className)
	{
		auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		if (!vm || a_className.empty()) {
			return "null";
		}
		RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> typeInfo;
		if (!vm->GetScriptObjectType1(RE::BSFixedString(a_className), typeInfo) || !typeInfo) {
			return "null";
		}
		nlohmann::json out;
		out["name"] = typeInfo->GetName();
		out["parent"] = typeInfo->GetParent() ? nlohmann::json(typeInfo->GetParent()->GetName()) : nlohmann::json(nullptr);
		out["linked"] = typeInfo->IsLinkedValid();

		nlohmann::json globals = nlohmann::json::array();
		if (const auto* it = typeInfo->GetGlobalFuncIter(); it) {
			for (std::uint32_t i = 0; i < typeInfo->GetNumGlobalFuncs(); ++i) {
				if (it[i].func) globals.push_back(FunctionToJson(*it[i].func));
			}
		}
		nlohmann::json members = nlohmann::json::array();
		if (const auto* it = typeInfo->GetMemberFuncIter(); it) {
			for (std::uint32_t i = 0; i < typeInfo->GetNumMemberFuncs(); ++i) {
				if (it[i].func) members.push_back(FunctionToJson(*it[i].func));
			}
		}
		nlohmann::json props = nlohmann::json::array();
		if (const auto* it = typeInfo->GetPropertyIter(); it) {
			for (std::uint32_t i = 0; i < typeInfo->GetNumProperties(); ++i) {
				props.push_back({ { "name", std::string(it[i].name.c_str()) }, { "type", TypeInfoToString(it[i].info.type) } });
			}
		}
		out["global_functions"] = std::move(globals);
		out["member_functions"] = std::move(members);
		out["properties"] = std::move(props);
		return out.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
	}

	std::optional<std::string> PapyrusBridge::DescribeScriptJson(std::string a_className)
	{
		if (a_className.empty()) {
			return std::nullopt;
		}
		return Engine::GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::string>(
			"PapyrusDescribeScript",
			[name = std::move(a_className)]() { return DescribeScriptOnGameThread(name); },
			std::chrono::milliseconds(1000));
	}

	std::vector<std::string> PapyrusBridge::ListLoadedScriptsOnGameThread()
	{
		std::vector<std::string> out;
		auto*                    vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		if (!vm) {
			return out;
		}
		RE::BSSpinLockGuard lk(vm->typeInfoLock);
		out.reserve(vm->objectTypeMap.size());
		for (const auto& [name, info] : vm->objectTypeMap) {
			out.emplace_back(name.c_str());
		}
		std::ranges::sort(out, [](const std::string& a, const std::string& b) {
			return Core::ToLowerAscii(a) < Core::ToLowerAscii(b);
		});
		return out;
	}

	std::vector<std::string> PapyrusBridge::ListLoadedScripts()
	{
		auto res = Engine::GameThreadDispatcher::GetSingleton()->RunSyncQuery<std::vector<std::string>>(
			"PapyrusListScripts",
			[]() { return ListLoadedScriptsOnGameThread(); },
			std::chrono::milliseconds(1000));
		return res ? std::move(*res) : std::vector<std::string>{};
	}

	nlohmann::json PapyrusBridge::VariableToJson(const RE::BSScript::Variable& a_var)
	{
		auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		return UnpackVariableToJson(a_var, vm ? vm->GetObjectHandlePolicy() : nullptr, 0);
	}

	std::vector<PapyrusBridge::UiCallResult> PapyrusBridge::GetRecentUiCallResults()
	{
		std::scoped_lock lk(g_uiResultsMutex);
		return { g_uiResults.begin(), g_uiResults.end() };
	}

	std::int32_t PapyrusBridge::PushMailboxChunk(const std::string& a_channel, std::string a_chunk)
	{
		if (a_channel.empty()) return -1;
		std::scoped_lock lk(g_mailboxMutex);
		if (g_mailboxes.find(a_channel) == g_mailboxes.end() && g_mailboxes.size() >= kMaxMailboxChannels) {
			return -1;
		}
		auto& vec = g_mailboxes[a_channel];
		if (vec.size() >= kMaxChunksPerChannel) {
			return -1;
		}
		vec.push_back(std::move(a_chunk));
		return static_cast<std::int32_t>(vec.size());
	}

	std::vector<std::string> PapyrusBridge::GetMailboxChunks(const std::string& a_channel)
	{
		if (a_channel.empty()) return {};
		std::scoped_lock lk(g_mailboxMutex);
		const auto       it = g_mailboxes.find(a_channel);
		if (it == g_mailboxes.end()) return {};
		return it->second;
	}

	bool PapyrusBridge::ClearMailboxChunks(const std::string& a_channel)
	{
		if (a_channel.empty()) return false;
		std::scoped_lock lk(g_mailboxMutex);
		return g_mailboxes.erase(a_channel) > 0;
	}

	void PapyrusBridge::ClearAllMailboxChunks()
	{
		std::scoped_lock lk(g_mailboxMutex);
		g_mailboxes.clear();
	}

	bool PapyrusBridge::SendModEvent(
		std::string a_eventName,
		std::string a_strArg,
		float       a_numArg,
		RE::FormID  a_senderFormId)
	{
		if (a_eventName.empty() || !std::isfinite(a_numArg)) {
			return false;
		}

		return Engine::GameThreadDispatcher::GetSingleton()->PostMutation(
			"SendModEvent",
			[eventName = std::move(a_eventName),
			 strArg = std::move(a_strArg),
			 a_numArg,
			 a_senderFormId]() {
				auto* source = SKSE::GetModCallbackEventSource();
				if (!source) {
					Core::Diagnostics::GetSingleton()->Record("warn", "Papyrus", "SKSE ModCallbackEventSource unavailable.");
					return;
				}
				auto* sender = a_senderFormId != 0 ? RE::TESForm::LookupByID(a_senderFormId) : nullptr;
				SKSE::ModCallbackEvent ev{
					RE::BSFixedString(eventName),
					RE::BSFixedString(strArg),
					a_numArg,
					sender
				};
				source->SendEvent(&ev);
			});
	}
}
