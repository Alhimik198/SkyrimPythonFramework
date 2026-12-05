Scriptname SPF_Bridge Hidden

; Returns semantic version of SkyrimPythonFramework, e.g. "0.1.0".
String Function GetVersion() Global Native

; Returns True once embedded CPython 3.13 worker runtime has finished bootstrapping.
Bool Function IsRuntimeReady() Global Native

; Pushes a JSON payload event ("source": "papyrus") to subscribed Python handlers.
Bool Function EmitEvent(String a_name, String a_jsonPayload = "{}") Global Native

; Pushes a JSON payload event enriched with FormID/EditorID/Name/StableKey from a Form reference.
Bool Function EmitEventWithForm(String a_name, Form a_form, String a_jsonPayload = "{}") Global Native

; Reads a string/JSON value from SPF StorageEngine ("save:<id>" or "global:<id>").
String Function GetStorageString(String a_scope, String a_key, String a_default = "") Global Native

; Writes a string/JSON value to SPF StorageEngine ("save:<id>" or "global:<id>").
Bool Function SetStorageString(String a_scope, String a_key, String a_value) Global Native

; Appends a string/JSON chunk to an in-memory mailbox channel (>128 array & string-length bypass).
; Returns the new chunk count for a_channel, or -1 on error / cap exceeded.
Int Function PushChunk(String a_channel, String a_chunk) Global Native

; Returns the number of queued chunks in a_channel.
Int Function GetChunkCount(String a_channel) Global Native

; Returns the chunk at 0-based a_index in a_channel, or "" if out of range.
String Function GetChunk(String a_channel, Int a_index) Global Native

; Clears all stored chunks for a_channel.
Bool Function ClearChunks(String a_channel) Global Native

; ---------------------------------------------------------------------------------------------
; Papyrus -> Python calls with a return value. LATENT: the calling script waits (like
; Utility.Wait) until Python answers. a_function is "<module_id>.<function>" or a name given to
; @spf.papyrus_callable("name"). a_argsJson is a JSON array ("[1, 2.5, \"text\"]"); a non-JSON
; string is passed as a single string argument. Forms are passed/returned as FormIDs.
; If SPF is not ready or the function is unknown the default value (""/0/0.0/False/None) is returned.
; Do not save while a call is pending for long: pending calls are not persisted across loads.
; ---------------------------------------------------------------------------------------------
String Function CallPython(String a_function, String a_argsJson = "[]") Global Native        ; JSON of result
String Function CallPythonString(String a_function, String a_argsJson = "[]") Global Native  ; str(result)
Int Function CallPythonInt(String a_function, String a_argsJson = "[]") Global Native
Float Function CallPythonFloat(String a_function, String a_argsJson = "[]") Global Native
Bool Function CallPythonBool(String a_function, String a_argsJson = "[]") Global Native
Form Function CallPythonForm(String a_function, String a_argsJson = "[]") Global Native     ; result = FormID
