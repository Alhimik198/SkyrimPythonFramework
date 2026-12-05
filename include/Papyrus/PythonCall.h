#pragma once

namespace SPF::Papyrus
{
	// Papyrus -> Python calls with a return value (latent natives on SPF_Bridge).
	//   String r = SPF_Bridge.CallPython("my_module.compute", "[1, 2.5, \"x\"]")   ; JSON result
	//   Int    n = SPF_Bridge.CallPythonInt("my_module.count", "[]")
	// The calling Papyrus stack is suspended (like Utility.Wait) until Python answers.
	// Python side: functions exported with @spf.papyrus_callable (spf.exports).
	class PythonCall
	{
	public:
		enum class Kind : std::uint8_t { kJson, kString, kInt, kFloat, kBool, kForm };

		static void Register(RE::BSScript::IVirtualMachine* a_vm);
		// From Python (any thread): deliver the result; resultJson is a JSON document.
		static bool Complete(const std::string& a_callId, bool a_ok, const std::string& a_resultJson);
		static void SweepTimeouts(std::chrono::milliseconds a_timeout);  // answers stale calls with defaults
		static void ClearOnRevert();
		static std::size_t PendingCount();
	};
}
