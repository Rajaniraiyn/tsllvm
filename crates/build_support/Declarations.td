// Canonical cross-language declarations. The C compatibility views keep
// their existing X-macro spellings so runtime consumers keep their ABI.
include "RuntimeAbi.td"

class CDefinitionFile<string path, code contents> {
  string Path = path;
  code Contents = contents;
}

def C_tsllvm_console_methods : CDefinitionFile<"runtime/abi/tsllvm_console_methods.def", [{// Native console formatters in enum ts_console_method order: C suffix,
// dyn::ConsoleMethod case (asserted against DynAttrs.td by ConsoleLowering.inc)
// and #dyn.console_method keyword. The frontend build generates its
// ConsoleFormatter from these rows.
#ifndef CONSOLE_METHOD
#define CONSOLE_METHOD(name, kind, keyword)
#endif
CONSOLE_METHOD(LOG, Log, log)
CONSOLE_METHOD(ERROR, Error, error)
CONSOLE_METHOD(ASSERT, Assert, assert)
CONSOLE_METHOD(GROUP, Group, group)
CONSOLE_METHOD(GROUP_END, GroupEnd, groupEnd)
CONSOLE_METHOD(COUNT, Count, count)
CONSOLE_METHOD(COUNT_RESET, CountReset, countReset)
CONSOLE_METHOD(DIR, Dir, dir)
#undef CONSOLE_METHOD
}]>;

def C_tsllvm_ffi_types : CDefinitionFile<"runtime/abi/tsllvm_ffi_types.def", [{// Node name, JS constant, and native signature code.
#ifndef FFI_TYPE
#define FFI_TYPE(...)
#endif
#ifndef FFI_SCALAR
#define FFI_SCALAR(...)
#endif
#ifndef FFI_ALIAS
#define FFI_ALIAS(...)
#endif
FFI_TYPE("void", VOID, 'v')
FFI_TYPE("pointer", POINTER, 'p')
FFI_TYPE("buffer", BUFFER, 'p')
FFI_TYPE("arraybuffer", ARRAY_BUFFER, 'p')
FFI_TYPE("function", FUNCTION, 'p')
FFI_TYPE("bool", BOOL, 'B')
FFI_TYPE("char", CHAR, 'c')
FFI_TYPE("string", STRING, 'p')
FFI_TYPE("float", FLOAT, 'f')
FFI_TYPE("double", DOUBLE, 'd')

// The runtime expands scalar metadata at each ABI boundary. Small integer
// bounds are inclusive. Wide integer bounds are handled as BigInt magnitudes.
// Node name, constant, code, memory suffix, C type, libffi type, boxing,
// conversion class, bounds (or raw float type), and diagnostic spelling.
FFI_SCALAR("int8", INT_8, 'b', Int8, int8_t, sint8, from_d, Integer, INT8_MIN, INT8_MAX, "an int8")
FFI_SCALAR("uint8", UINT_8, 'B', Uint8, uint8_t, uint8, from_d, Integer, 0, UINT8_MAX, "a uint8")
FFI_SCALAR("int16", INT_16, 's', Int16, int16_t, sint16, from_d, Integer, INT16_MIN, INT16_MAX, "an int16")
FFI_SCALAR("uint16", UINT_16, 'S', Uint16, uint16_t, uint16, from_d, Integer, 0, UINT16_MAX, "a uint16")
FFI_SCALAR("int32", INT_32, 'i', Int32, int32_t, sint32, from_d, Integer, INT32_MIN, INT32_MAX, "an int32")
FFI_SCALAR("uint32", UINT_32, 'I', Uint32, uint32_t, uint32, from_d, Integer, 0, UINT32_MAX, "a uint32")
FFI_SCALAR("int64", INT_64, 'l', Int64, int64_t, sint64, big_from_i64, Wide, INT64_MIN, INT64_MAX, "an int64")
FFI_SCALAR("uint64", UINT_64, 'L', Uint64, uint64_t, uint64, big_from_u64, Wide, 0, UINT64_MAX, "a uint64")
FFI_SCALAR("float32", FLOAT_32, 'f', Float32, float, float, from_d, Float, uint32_t, 0, "a float")
FFI_SCALAR("float64", FLOAT_64, 'd', Float64, double, double, from_d, Float, uint64_t, 0, "a double")

FFI_ALIAS("i8", 'b')
FFI_ALIAS("u8", 'B')
FFI_ALIAS("i16", 's')
FFI_ALIAS("u16", 'S')
FFI_ALIAS("i32", 'i')
FFI_ALIAS("u32", 'I')
FFI_ALIAS("i64", 'l')
FFI_ALIAS("u64", 'L')
FFI_ALIAS("f32", 'f')
FFI_ALIAS("f64", 'd')
FFI_ALIAS("ptr", 'p')
FFI_ALIAS("str", 'p')
#undef FFI_TYPE
#undef FFI_SCALAR
#undef FFI_ALIAS
}]>;

def C_tsllvm_intl_units : CDefinitionFile<"runtime/abi/tsllvm_intl_units.def", [{// Simple units exposed by the pinned Node Intl.supportedValuesOf("unit").
#ifndef TSLLVM_INTL_UNIT
#define TSLLVM_INTL_UNIT(...)
#endif
TSLLVM_INTL_UNIT("acre")
TSLLVM_INTL_UNIT("bit")
TSLLVM_INTL_UNIT("byte")
TSLLVM_INTL_UNIT("celsius")
TSLLVM_INTL_UNIT("centimeter")
TSLLVM_INTL_UNIT("day")
TSLLVM_INTL_UNIT("degree")
TSLLVM_INTL_UNIT("fahrenheit")
TSLLVM_INTL_UNIT("fluid-ounce")
TSLLVM_INTL_UNIT("foot")
TSLLVM_INTL_UNIT("gallon")
TSLLVM_INTL_UNIT("gigabit")
TSLLVM_INTL_UNIT("gigabyte")
TSLLVM_INTL_UNIT("gram")
TSLLVM_INTL_UNIT("hectare")
TSLLVM_INTL_UNIT("hour")
TSLLVM_INTL_UNIT("inch")
TSLLVM_INTL_UNIT("kilobit")
TSLLVM_INTL_UNIT("kilobyte")
TSLLVM_INTL_UNIT("kilogram")
TSLLVM_INTL_UNIT("kilometer")
TSLLVM_INTL_UNIT("liter")
TSLLVM_INTL_UNIT("megabit")
TSLLVM_INTL_UNIT("megabyte")
TSLLVM_INTL_UNIT("meter")
TSLLVM_INTL_UNIT("microsecond")
TSLLVM_INTL_UNIT("mile")
TSLLVM_INTL_UNIT("mile-scandinavian")
TSLLVM_INTL_UNIT("milliliter")
TSLLVM_INTL_UNIT("millimeter")
TSLLVM_INTL_UNIT("millisecond")
TSLLVM_INTL_UNIT("minute")
TSLLVM_INTL_UNIT("month")
TSLLVM_INTL_UNIT("nanosecond")
TSLLVM_INTL_UNIT("ounce")
TSLLVM_INTL_UNIT("percent")
TSLLVM_INTL_UNIT("petabyte")
TSLLVM_INTL_UNIT("pound")
TSLLVM_INTL_UNIT("second")
TSLLVM_INTL_UNIT("stone")
TSLLVM_INTL_UNIT("terabit")
TSLLVM_INTL_UNIT("terabyte")
TSLLVM_INTL_UNIT("week")
TSLLVM_INTL_UNIT("yard")
TSLLVM_INTL_UNIT("year")
#undef TSLLVM_INTL_UNIT
}]>;

def C_tsllvm_intrinsic_entries : CDefinitionFile<"runtime/abi/tsllvm_intrinsic_entries.def", [{// Project the manifest's static call entries with their native symbol names.
// BUILTIN_ENTRY(id, symbol, boxed_call) emits a C adapter when needed.
// MATH_ENTRY(id, symbol, scalar_intrinsic) names an existing C adapter.
#ifndef BUILTIN_ENTRY
#define BUILTIN_ENTRY(...)
#endif
#ifndef MATH_ENTRY
#define MATH_ENTRY(...)
#endif
#define CALL_BUILTIN(handler)                                                   \
  handler(TSV_UNDEFINED, TSV_UNDEFINED, args, count, TSV_UNDEFINED)
#define CONSOLE(name, formatter, args_policy, effects, specialization)          \
  BUILTIN_ENTRY(INTR_##name, tsllvm_rt_builtin_##name,                           \
                dispatch_console(TS_CONSOLE_##formatter, args, count))
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)           \
  BUILTIN_ENTRY(INTR_##name, tsllvm_rt_builtin_##name, CALL_BUILTIN(handler))
#define GLOBAL_METHOD(owner, name, arity, handler, effects)                     \
  BUILTIN_ENTRY(INTR_##owner##_##name, tsllvm_rt_builtin_##owner##_##name,      \
                CALL_BUILTIN(handler))
#define INTERNAL(name, handler)                                                 \
  BUILTIN_ENTRY(INTR_##name, tsllvm_rt_builtin_##name, handler(args, count))
#define MATH_METHOD(name, arity, policy, entry, scalar)                          \
  MATH_ENTRY(INTR_Math_##name, tsllvm_rt_math_##name, scalar)
#include "tsllvm_intrinsics.def"
#undef CALL_BUILTIN
#undef BUILTIN_ENTRY
#undef MATH_ENTRY
}]>;

def C_tsllvm_intrinsics : CDefinitionFile<"runtime/abi/tsllvm_intrinsics.def", [{// The intrinsic manifest. Consumers define only the row macros they expand;
// the rest default to empty, and all are undefined at the end. ARRAY_METHOD
// selects the array section; GENERATOR_PROTOTYPE_METHODS and ITERATOR_HELPERS
// select theirs.
#ifdef ARRAY_METHOD
#define TSLLVM_ARRAY_METHODS
#endif
#ifndef METHOD
#define METHOD(...)
#endif
#ifndef BUILTIN_MODULE
#define BUILTIN_MODULE(...)
#endif
#ifndef BUILTIN_MODULE_PATH
#define BUILTIN_MODULE_PATH(name, load, mode, path) BUILTIN_MODULE(name, load, mode)
#endif
#ifndef BUILTIN_EXPORTS
#define BUILTIN_EXPORTS(...)
#endif
#ifndef BUILTIN_METHOD
#define BUILTIN_METHOD(...)
#endif
#ifndef NODE_EVENT_METHOD
#define NODE_EVENT_METHOD(...)
#endif
#ifndef NODE_EVENT_ALIAS
#define NODE_EVENT_ALIAS(...)
#endif
#ifndef NODE_URL_PARAM_METHOD
#define NODE_URL_PARAM_METHOD(...)
#endif
#ifndef OPTIONAL_REALM_VALUE
#define OPTIONAL_REALM_VALUE(...)
#endif
#ifndef REALM_ACCESSOR
#define REALM_ACCESSOR(...)
#endif
#ifndef NODE_BUFFER_NUMBER
#define NODE_BUFFER_NUMBER(...)
#endif
#ifndef NODE_BUFFER_ALIAS
#define NODE_BUFFER_ALIAS(...)
#endif
#ifndef NODE_BUFFER_METHOD
#define NODE_BUFFER_METHOD(...)
#endif
#ifndef NODE_BUFFER_FACTORY
#define NODE_BUFFER_FACTORY(...)
#endif
#ifndef ASYNC_CONSTRUCTOR
#define ASYNC_CONSTRUCTOR(...)
#endif
#ifndef ASYNC_FUNCTION
#define ASYNC_FUNCTION(...)
#endif
#ifndef TIMER_FUNCTION
#define TIMER_FUNCTION(...)
#endif
#ifndef ASYNC_VALUE
#define ASYNC_VALUE(...)
#endif
#ifndef PROMISE_METHOD
#define PROMISE_METHOD(...)
#endif
#ifndef PROMISE_SYMBOL_GETTER
#define PROMISE_SYMBOL_GETTER(...)
#endif
#ifndef ASYNC_DISPOSABLE_METHOD
#define ASYNC_DISPOSABLE_METHOD(...)
#endif
#ifndef HOST_METHOD
#define HOST_METHOD(...)
#endif
#ifndef HOST_ALIAS
#define HOST_ALIAS(...)
#endif
#ifndef HOST_SYMBOL_METHOD
#define HOST_SYMBOL_METHOD(...)
#endif
#ifndef HOST_EXPORT
#define HOST_EXPORT(...)
#endif
#ifndef HOST_ACCESSOR
#define HOST_ACCESSOR(...)
#endif
#ifndef CONSOLE
#define CONSOLE(...)
#endif
#ifndef REALM_VALUE
#define REALM_VALUE(...)
#endif
#ifndef REALM_CONSTANT
#define REALM_CONSTANT(...)
#endif
#ifndef CONSTRUCTOR
#define CONSTRUCTOR(...)
#endif
#ifndef NAMESPACE
#define NAMESPACE(...)
#endif
#ifndef MATH_METHOD
#define MATH_METHOD(...)
#endif
#ifndef MATH_CONSTANT
#define MATH_CONSTANT(...)
#endif
#ifndef NUMBER_GLOBAL
#define NUMBER_GLOBAL(...)
#endif
#ifndef GLOBAL_METHOD
#define GLOBAL_METHOD(...)
#endif
#ifndef INTERNAL
#define INTERNAL(...)
#endif
#ifndef SYMBOL_GETTER
#define SYMBOL_GETTER(...)
#endif
#ifndef GETTER
#define GETTER(...)
#endif
#ifndef INTRINSIC_TAG
#define INTRINSIC_TAG(...)
#endif
#ifndef SYMBOL_ALIAS
#define SYMBOL_ALIAS(...)
#endif
#ifndef ALIAS
#define ALIAS(...)
#endif
#ifndef SYMBOL_METHOD
#define SYMBOL_METHOD(...)
#endif
#ifndef NUMBER_CONSTANT
#define NUMBER_CONSTANT(...)
#endif
#ifndef OPTIONAL_METHOD
#define OPTIONAL_METHOD(...)
#endif
#ifndef NATIVE_ITERATOR_PROTOTYPE
#define NATIVE_ITERATOR_PROTOTYPE(...)
#endif
#ifndef WELL_KNOWN
#define WELL_KNOWN(...)
#endif
#ifndef ERROR_CONSTRUCTOR
#define ERROR_CONSTRUCTOR(...)
#endif
#ifndef ERROR_STATIC_METHOD
#define ERROR_STATIC_METHOD(...)
#endif
#ifndef ITERATOR_CONSTRUCTOR
#define ITERATOR_CONSTRUCTOR(...)
#endif
#ifndef LAZY_METHOD
#define LAZY_METHOD(...)
#endif
#ifndef ACCESSOR
#define ACCESSOR(...)
#endif
#ifndef SYMBOL_ACCESSOR
#define SYMBOL_ACCESSOR(...)
#endif
#ifndef ARRAY_METHOD
#define ARRAY_METHOD(...)
#endif
#ifndef ARRAY_PROTOTYPE_ALIAS
#define ARRAY_PROTOTYPE_ALIAS(...)
#endif
#ifndef ARRAY_STATIC_GETTER
#define ARRAY_STATIC_GETTER(...)
#endif
#ifdef GENERATOR_PROTOTYPE_METHODS
// Both native generator families install these methods in this order.
METHOD(GeneratorPrototype, next, 1, generator_next, ReadWriteOrCall)
METHOD(GeneratorPrototype, return, 1, generator_return, ReadWriteOrCall)
METHOD(GeneratorPrototype, throw, 1, generator_throw, ReadWriteOrCall)
#elif !defined(TSLLVM_ARRAY_METHODS)
#ifndef ITERATOR_HELPERS

// Built-in module descriptors follow Node's synchronization order. The named
// export list follows the original own enumerable property order.
BUILTIN_MODULE(console, load_node_console, Default)
BUILTIN_MODULE(module, load_node_module, NamedOnly)
BUILTIN_MODULE(process, load_node_process, Dispatcher)
BUILTIN_MODULE(timers, load_node_timers, Dispatcher)
BUILTIN_MODULE(ffi, load_node_ffi, PrefixedNamedOnly)
BUILTIN_MODULE(buffer, load_node_buffer, Default)
BUILTIN_MODULE(fs, load_node_fs, LazyDispatcher)
BUILTIN_MODULE(path, load_node_path, Default)
BUILTIN_MODULE(os, load_node_os, Default)
BUILTIN_MODULE(util, load_node_util, LazyDispatcher)
BUILTIN_MODULE(url, load_node_url, Default)
BUILTIN_MODULE(events, load_node_events, LazyDispatcher)
BUILTIN_MODULE_PATH(fs_promises, load_node_fs_promises, Dispatcher, "fs/promises")
BUILTIN_MODULE_PATH(path_posix, load_node_path_posix, PropertyAlias, "path/posix")
BUILTIN_MODULE_PATH(path_win32, load_node_path_win32, PropertyAlias, "path/win32")
BUILTIN_MODULE_PATH(dns_promises, load_node_dns_promises, LazyDispatcher, "dns/promises")
BUILTIN_MODULE(tty, load_node_tty, Default)
BUILTIN_MODULE(perf_hooks, load_node_perf_hooks, Default)
BUILTIN_EXPORTS(console, "log", "info", "debug", "warn", "error", "assert", "count", "countReset", "group", "groupEnd", "groupCollapsed", "dir")
BUILTIN_EXPORTS(module, "syncBuiltinESMExports")
BUILTIN_EXPORTS(process, "exitCode", "exit", "nextTick", "argv", "argv0", "execPath", "env", "pid", "arch", "platform", "cwd", "hrtime", "stdout", "stderr")
BUILTIN_EXPORTS(timers, "setTimeout", "clearTimeout", "setImmediate", "clearImmediate", "setInterval", "clearInterval")
BUILTIN_EXPORTS(buffer, "Buffer")
BUILTIN_EXPORTS(tty, "isatty")
BUILTIN_EXPORTS(perf_hooks, "performance")
BUILTIN_EXPORTS(events, "getEventListeners", "listenerCount", "EventEmitter", "usingDomains", "captureRejectionSymbol", "captureRejections", "errorMonitor", "defaultMaxListeners")
BUILTIN_EXPORTS(util, "format", "inspect", "promisify", "types")
BUILTIN_EXPORTS(url, "URLSearchParams")
BUILTIN_EXPORTS(os, "arch", "availableParallelism", "cpus", "endianness", "freemem", "getPriority", "homedir", "hostname", "loadavg", "networkInterfaces", "platform", "release", "setPriority", "tmpdir", "totalmem", "type", "userInfo", "uptime", "version", "machine", "constants", "EOL", "devNull")
BUILTIN_EXPORTS(path, "resolve", "normalize", "isAbsolute", "join", "relative", "toNamespacedPath", "dirname", "basename", "extname", "format", "parse", "sep", "delimiter", "win32", "posix", "_makeLong")
BUILTIN_EXPORTS(path_posix, "resolve", "normalize", "isAbsolute", "join", "relative", "toNamespacedPath", "dirname", "basename", "extname", "format", "parse", "sep", "delimiter", "win32", "posix", "_makeLong")
BUILTIN_EXPORTS(path_win32, "resolve", "normalize", "isAbsolute", "join", "relative", "toNamespacedPath", "dirname", "basename", "extname", "format", "parse", "sep", "delimiter", "win32", "posix", "_makeLong")
BUILTIN_EXPORTS(fs_promises, "access", "unlink", "rename", "readFile", "writeFile", "appendFile")
BUILTIN_EXPORTS(dns_promises, "lookupService")
BUILTIN_EXPORTS(fs, "appendFileSync", "accessSync", "closeSync", "Dirent", "existsSync", "fstatSync", "fsyncSync", "lstatSync", "mkdirSync", "openSync", "readdirSync", "readFileSync", "readSync", "renameSync", "rmdirSync", "rmSync", "statSync", "unlinkSync", "writeFileSync", "writeSync", "promises")
BUILTIN_EXPORTS(ffi, "dlopen", "dlclose", "dlsym", "getInt8", "getUint8", "getInt16", "getUint16", "getInt32", "getUint32", "getInt64", "getUint64", "getFloat32", "getFloat64", "getRawPointer", "setInt8", "setUint8", "setInt16", "setUint16", "setInt32", "setUint32", "setInt64", "setUint64", "setFloat32", "setFloat64", "suffix", "toArrayBuffer", "toString", "types")
BUILTIN_METHOD(module, syncBuiltinESMExports, 0, sync_builtin_esm_exports)
BUILTIN_METHOD(fs, appendFileSync, 3, node_fs_appendFileSync)
BUILTIN_METHOD(fs, accessSync, 2, node_fs_accessSync)
BUILTIN_METHOD(fs, closeSync, 1, node_fs_closeSync)
BUILTIN_METHOD(fs, existsSync, 1, node_fs_existsSync)
BUILTIN_METHOD(fs, fstatSync, 1, node_fs_fstatSync)
BUILTIN_METHOD(fs, fsyncSync, 1, node_fs_fsyncSync)
BUILTIN_METHOD(fs, lstatSync, 1, node_fs_lstatSync)
BUILTIN_METHOD(fs, mkdirSync, 2, node_fs_mkdirSync)
BUILTIN_METHOD(fs, openSync, 3, node_fs_openSync)
BUILTIN_METHOD(fs, readdirSync, 2, node_fs_readdirSync)
BUILTIN_METHOD(fs, readFileSync, 2, node_fs_readFileSync)
BUILTIN_METHOD(fs, readSync, 5, node_fs_readSync)
BUILTIN_METHOD(fs, renameSync, 2, node_fs_renameSync)
BUILTIN_METHOD(fs, rmdirSync, 2, node_fs_rmdirSync)
BUILTIN_METHOD(fs, rmSync, 2, node_fs_rmSync)
BUILTIN_METHOD(fs, statSync, 1, node_fs_statSync)
BUILTIN_METHOD(fs, unlinkSync, 1, node_fs_unlinkSync)
BUILTIN_METHOD(fs, writeFileSync, 3, node_fs_writeFileSync)
BUILTIN_METHOD(fs, writeSync, 5, node_fs_writeSync)
BUILTIN_METHOD(fs_promises, access, 1, node_fs_promise_access)
BUILTIN_METHOD(fs_promises, unlink, 1, node_fs_promise_unlink)
BUILTIN_METHOD(fs_promises, rename, 2, node_fs_promise_rename)
BUILTIN_METHOD(fs_promises, readFile, 2, node_fs_promise_readFile)
BUILTIN_METHOD(fs_promises, writeFile, 3, node_fs_promise_writeFile)
BUILTIN_METHOD(fs_promises, appendFile, 3, node_fs_promise_appendFile)
BUILTIN_METHOD(dns_promises, lookupService, 2, node_dns_lookupService)
BUILTIN_METHOD(path_posix, resolve, 0, node_path_posix_resolve)
BUILTIN_METHOD(path_posix, normalize, 1, node_path_posix_normalize)
BUILTIN_METHOD(path_posix, isAbsolute, 1, node_path_posix_isAbsolute)
BUILTIN_METHOD(path_posix, join, 0, node_path_posix_join)
BUILTIN_METHOD(path_posix, relative, 2, node_path_posix_relative)
BUILTIN_METHOD(path_posix, toNamespacedPath, 1, node_path_posix_toNamespacedPath)
BUILTIN_METHOD(path_posix, dirname, 1, node_path_posix_dirname)
BUILTIN_METHOD(path_posix, basename, 2, node_path_posix_basename)
BUILTIN_METHOD(path_posix, extname, 1, node_path_posix_extname)
BUILTIN_METHOD(path_posix, format, 1, node_path_posix_format)
BUILTIN_METHOD(path_posix, parse, 1, node_path_posix_parse)
BUILTIN_METHOD(path_win32, resolve, 0, node_path_win32_resolve)
BUILTIN_METHOD(path_win32, normalize, 1, node_path_win32_normalize)
BUILTIN_METHOD(path_win32, isAbsolute, 1, node_path_win32_isAbsolute)
BUILTIN_METHOD(path_win32, join, 0, node_path_win32_join)
BUILTIN_METHOD(path_win32, relative, 2, node_path_win32_relative)
BUILTIN_METHOD(path_win32, toNamespacedPath, 1, node_path_win32_toNamespacedPath)
BUILTIN_METHOD(path_win32, dirname, 1, node_path_win32_dirname)
BUILTIN_METHOD(path_win32, basename, 2, node_path_win32_basename)
BUILTIN_METHOD(path_win32, extname, 1, node_path_win32_extname)
BUILTIN_METHOD(path_win32, format, 1, node_path_win32_format)
BUILTIN_METHOD(path_win32, parse, 1, node_path_win32_parse)
BUILTIN_METHOD(os, arch, 0, node_os_arch)
BUILTIN_METHOD(os, availableParallelism, 0, node_os_availableParallelism)
BUILTIN_METHOD(os, cpus, 0, node_os_cpus)
BUILTIN_METHOD(os, endianness, 0, node_os_endianness)
BUILTIN_METHOD(os, freemem, 0, node_os_freemem)
BUILTIN_METHOD(os, getPriority, 1, node_os_getPriority)
BUILTIN_METHOD(os, homedir, 0, node_os_homedir)
BUILTIN_METHOD(os, hostname, 0, node_os_hostname)
BUILTIN_METHOD(os, loadavg, 0, node_os_loadavg)
BUILTIN_METHOD(os, networkInterfaces, 0, node_os_networkInterfaces)
BUILTIN_METHOD(os, platform, 0, node_os_platform)
BUILTIN_METHOD(os, release, 0, node_os_release)
BUILTIN_METHOD(os, setPriority, 2, node_os_setPriority)
BUILTIN_METHOD(os, tmpdir, 0, node_os_tmpdir)
BUILTIN_METHOD(os, totalmem, 0, node_os_totalmem)
BUILTIN_METHOD(os, type, 0, node_os_type)
BUILTIN_METHOD(os, userInfo, 1, node_os_userInfo)
BUILTIN_METHOD(os, uptime, 0, node_os_uptime)
BUILTIN_METHOD(os, version, 0, node_os_version)
BUILTIN_METHOD(os, machine, 0, node_os_machine)
BUILTIN_METHOD(util, format, 0, node_util_format)
BUILTIN_METHOD(util, inspect, 2, node_util_inspect)
BUILTIN_METHOD(util, promisify, 1, node_util_promisify)
BUILTIN_METHOD(events, getEventListeners, 2, node_event_getEventListeners)
BUILTIN_METHOD(events, listenerCount, 2, node_event_static_listenerCount)

NODE_EVENT_METHOD(setMaxListeners, 1, node_event_setMaxListeners)
NODE_EVENT_METHOD(getMaxListeners, 0, node_event_getMaxListeners)
NODE_EVENT_METHOD(emit, 1, node_event_emit)
NODE_EVENT_METHOD(addListener, 2, node_event_addListener)
NODE_EVENT_ALIAS(on, addListener)
NODE_EVENT_METHOD(prependListener, 2, node_event_prependListener)
NODE_EVENT_METHOD(once, 2, node_event_once)
NODE_EVENT_METHOD(prependOnceListener, 2, node_event_prependOnceListener)
NODE_EVENT_METHOD(removeListener, 2, node_event_removeListener)
NODE_EVENT_ALIAS(off, removeListener)
NODE_EVENT_METHOD(removeAllListeners, 1, node_event_removeAllListeners)
NODE_EVENT_METHOD(listeners, 1, node_event_listeners)
NODE_EVENT_METHOD(rawListeners, 1, node_event_rawListeners)
NODE_EVENT_METHOD(listenerCount, 2, node_event_listenerCount)
NODE_EVENT_METHOD(eventNames, 0, node_event_eventNames)

NODE_URL_PARAM_METHOD(append, 2)
NODE_URL_PARAM_METHOD(delete, 1)
NODE_URL_PARAM_METHOD(get, 1)
NODE_URL_PARAM_METHOD(getAll, 1)
NODE_URL_PARAM_METHOD(has, 1)
NODE_URL_PARAM_METHOD(set, 2)
NODE_URL_PARAM_METHOD(sort, 0)
NODE_URL_PARAM_METHOD(entries, 0)
NODE_URL_PARAM_METHOD(forEach, 1)
NODE_URL_PARAM_METHOD(keys, 0)
NODE_URL_PARAM_METHOD(values, 0)
NODE_URL_PARAM_METHOD(toString, 0)

OPTIONAL_REALM_VALUE(URLSearchParams, RT_LINKED(TSLLVM_LINK_NODE_URL) ? node_url_params_constructor() : 0)
OPTIONAL_REALM_VALUE(Performance, RT_LINKED(TSLLVM_LINK_NODE_PERFORMANCE) ? node_performance_constructor() : 0)
OPTIONAL_REALM_VALUE(TextEncoder, RT_LINKED(TSLLVM_LINK_WEB_TEXT) ? text_encoder_constructor() : 0)
OPTIONAL_REALM_VALUE(TextDecoder, RT_LINKED(TSLLVM_LINK_WEB_TEXT_DECODER) ? text_decoder_constructor() : 0)

REALM_ACCESSOR(Buffer, node_buffer_get, node_buffer_set, NODE_BUFFER, CONFIGURABLE, "")
REALM_ACCESSOR(performance, node_performance_get, node_performance_set, NODE_PERFORMANCE, ENUMERABLE | CONFIGURABLE, " performance")
NODE_BUFFER_NUMBER(readBigUInt64LE, 0, "readBigUInt64LE", BIG_UNSIGNED, 8, true, false)
NODE_BUFFER_NUMBER(readBigUInt64BE, 0, "readBigUInt64BE", BIG_UNSIGNED, 8, false, false)
NODE_BUFFER_ALIAS(proto, readBigUint64LE, readBigUInt64LE)
NODE_BUFFER_ALIAS(proto, readBigUint64BE, readBigUInt64BE)
NODE_BUFFER_NUMBER(readBigInt64LE, 0, "readBigInt64LE", BIG_SIGNED, 8, true, false)
NODE_BUFFER_NUMBER(readBigInt64BE, 0, "readBigInt64BE", BIG_SIGNED, 8, false, false)
NODE_BUFFER_NUMBER(writeBigUInt64LE, 1, "writeBigUInt64LE", BIG_UNSIGNED, 8, true, true)
NODE_BUFFER_NUMBER(writeBigUInt64BE, 1, "writeBigUInt64BE", BIG_UNSIGNED, 8, false, true)
NODE_BUFFER_ALIAS(proto, writeBigUint64LE, writeBigUInt64LE)
NODE_BUFFER_ALIAS(proto, writeBigUint64BE, writeBigUInt64BE)
NODE_BUFFER_NUMBER(writeBigInt64LE, 1, "writeBigInt64LE", BIG_SIGNED, 8, true, true)
NODE_BUFFER_NUMBER(writeBigInt64BE, 1, "writeBigInt64BE", BIG_SIGNED, 8, false, true)
NODE_BUFFER_NUMBER(readUIntLE, 2, "readUIntLE", UNSIGNED, 0, true, false)
NODE_BUFFER_NUMBER(readUInt32LE, 1, "", UNSIGNED, 4, true, false)
NODE_BUFFER_NUMBER(readUInt16LE, 1, "", UNSIGNED, 2, true, false)
NODE_BUFFER_NUMBER(readUInt8, 1, "", UNSIGNED, 1, true, false)
NODE_BUFFER_NUMBER(readUIntBE, 2, "readUIntBE", UNSIGNED, 0, false, false)
NODE_BUFFER_NUMBER(readUInt32BE, 1, "", UNSIGNED, 4, false, false)
NODE_BUFFER_NUMBER(readUInt16BE, 1, "", UNSIGNED, 2, false, false)
NODE_BUFFER_ALIAS(proto, readUintLE, readUIntLE)
NODE_BUFFER_ALIAS(proto, readUint32LE, readUInt32LE)
NODE_BUFFER_ALIAS(proto, readUint16LE, readUInt16LE)
NODE_BUFFER_ALIAS(proto, readUint8, readUInt8)
NODE_BUFFER_ALIAS(proto, readUintBE, readUIntBE)
NODE_BUFFER_ALIAS(proto, readUint32BE, readUInt32BE)
NODE_BUFFER_ALIAS(proto, readUint16BE, readUInt16BE)
NODE_BUFFER_NUMBER(readIntLE, 2, "readIntLE", SIGNED, 0, true, false)
NODE_BUFFER_NUMBER(readInt32LE, 1, "", SIGNED, 4, true, false)
NODE_BUFFER_NUMBER(readInt16LE, 1, "", SIGNED, 2, true, false)
NODE_BUFFER_NUMBER(readInt8, 1, "", SIGNED, 1, true, false)
NODE_BUFFER_NUMBER(readIntBE, 2, "readIntBE", SIGNED, 0, false, false)
NODE_BUFFER_NUMBER(readInt32BE, 1, "", SIGNED, 4, false, false)
NODE_BUFFER_NUMBER(readInt16BE, 1, "", SIGNED, 2, false, false)
NODE_BUFFER_NUMBER(writeUIntLE, 3, "writeUIntLE", UNSIGNED, 0, true, true)
NODE_BUFFER_NUMBER(writeUInt32LE, 1, "writeUInt32LE", UNSIGNED, 4, true, true)
NODE_BUFFER_NUMBER(writeUInt16LE, 1, "writeUInt16LE", UNSIGNED, 2, true, true)
NODE_BUFFER_NUMBER(writeUInt8, 1, "writeUInt8", UNSIGNED, 1, true, true)
NODE_BUFFER_NUMBER(writeUIntBE, 3, "writeUIntBE", UNSIGNED, 0, false, true)
NODE_BUFFER_NUMBER(writeUInt32BE, 1, "writeUInt32BE", UNSIGNED, 4, false, true)
NODE_BUFFER_NUMBER(writeUInt16BE, 1, "writeUInt16BE", UNSIGNED, 2, false, true)
NODE_BUFFER_ALIAS(proto, writeUintLE, writeUIntLE)
NODE_BUFFER_ALIAS(proto, writeUint32LE, writeUInt32LE)
NODE_BUFFER_ALIAS(proto, writeUint16LE, writeUInt16LE)
NODE_BUFFER_ALIAS(proto, writeUint8, writeUInt8)
NODE_BUFFER_ALIAS(proto, writeUintBE, writeUIntBE)
NODE_BUFFER_ALIAS(proto, writeUint32BE, writeUInt32BE)
NODE_BUFFER_ALIAS(proto, writeUint16BE, writeUInt16BE)
NODE_BUFFER_NUMBER(writeIntLE, 3, "writeIntLE", SIGNED, 0, true, true)
NODE_BUFFER_NUMBER(writeInt32LE, 1, "writeInt32LE", SIGNED, 4, true, true)
NODE_BUFFER_NUMBER(writeInt16LE, 1, "writeInt16LE", SIGNED, 2, true, true)
NODE_BUFFER_NUMBER(writeInt8, 1, "writeInt8", SIGNED, 1, true, true)
NODE_BUFFER_NUMBER(writeIntBE, 3, "writeIntBE", SIGNED, 0, false, true)
NODE_BUFFER_NUMBER(writeInt32BE, 1, "writeInt32BE", SIGNED, 4, false, true)
NODE_BUFFER_NUMBER(writeInt16BE, 1, "writeInt16BE", SIGNED, 2, false, true)
NODE_BUFFER_NUMBER(readFloatLE, 0, "readFloatForwards", FLOAT, 4, true, false)
NODE_BUFFER_NUMBER(readFloatBE, 0, "readFloatBackwards", FLOAT, 4, false, false)
NODE_BUFFER_NUMBER(readDoubleLE, 0, "readDoubleForwards", FLOAT, 8, true, false)
NODE_BUFFER_NUMBER(readDoubleBE, 0, "readDoubleBackwards", FLOAT, 8, false, false)
NODE_BUFFER_NUMBER(writeFloatLE, 1, "writeFloatForwards", FLOAT, 4, true, true)
NODE_BUFFER_NUMBER(writeFloatBE, 1, "writeFloatBackwards", FLOAT, 4, false, true)
NODE_BUFFER_NUMBER(writeDoubleLE, 1, "writeDoubleForwards", FLOAT, 8, true, true)
NODE_BUFFER_NUMBER(writeDoubleBE, 1, "writeDoubleBackwards", FLOAT, 8, false, true)
NODE_BUFFER_METHOD(ctor, from, 3, node_buffer_from)
NODE_BUFFER_METHOD(ctor, alloc, 3, node_buffer_alloc)
NODE_BUFFER_FACTORY(allocUnsafe, 2, node_buffer_alloc_unsafe)
NODE_BUFFER_FACTORY(allocUnsafeSlow, 2, node_buffer_alloc_unsafe_slow)
NODE_BUFFER_METHOD(ctor, isBuffer, 1, node_buffer_is_buffer)
NODE_BUFFER_METHOD(ctor, compare, 2, node_buffer_compare)
NODE_BUFFER_METHOD(ctor, isEncoding, 1, node_buffer_is_encoding)
NODE_BUFFER_METHOD(ctor, concat, 2, node_buffer_concat)
NODE_BUFFER_METHOD(ctor, byteLength, 2, node_buffer_byte_length)
NODE_BUFFER_METHOD(proto, toString, 3, node_buffer_to_string)
NODE_BUFFER_METHOD(proto, toJSON, 0, node_buffer_to_json)
NODE_BUFFER_METHOD(proto, subarray, 2, node_buffer_subarray)
NODE_BUFFER_METHOD(proto, slice, 2, node_buffer_slice)
NODE_BUFFER_ALIAS(proto, toLocaleString, toString)

// Dispatcher-backed globals and their native members. These records install
// only when the program uses the dispatcher (or lazily for internal promises).
ASYNC_CONSTRUCTOR(Promise, 1, promise_call, promise_construct, init_promise, promise_constructor)
ASYNC_CONSTRUCTOR(AggregateError, 2, aggregate_error_call, aggregate_error_call, init_aggregate_error, aggregate_error_constructor)
ASYNC_CONSTRUCTOR(AsyncDisposableStack, 0, async_disposable_stack_call, async_disposable_stack_construct, init_async_disposable_stack, async_disposable_stack_constructor)
ASYNC_FUNCTION(queueMicrotask, 1, queue_microtask)
TIMER_FUNCTION(setTimeout, 2, set_timeout)
TIMER_FUNCTION(clearTimeout, 1, clear_timeout)
TIMER_FUNCTION(setImmediate, 1, set_immediate)
TIMER_FUNCTION(clearImmediate, 1, clear_immediate)
TIMER_FUNCTION(setInterval, 2, set_interval)
TIMER_FUNCTION(clearInterval, 1, clear_timeout)
ASYNC_VALUE(process, host_process)

PROMISE_METHOD(promise_prototype, then, 2, promise_then)
PROMISE_METHOD(promise_prototype, catch, 1, promise_catch)
PROMISE_METHOD(promise_prototype, finally, 1, promise_finally)
PROMISE_METHOD(promise_constructor, resolve, 1, promise_static_resolve)
PROMISE_METHOD(promise_constructor, reject, 1, promise_static_reject)
PROMISE_METHOD(promise_constructor, all, 1, promise_all)
PROMISE_METHOD(promise_constructor, allSettled, 1, promise_all_settled)
PROMISE_METHOD(promise_constructor, any, 1, promise_any)
PROMISE_METHOD(promise_constructor, race, 1, promise_race)
PROMISE_METHOD(promise_constructor, try, 1, promise_try)
PROMISE_METHOD(promise_constructor, withResolvers, 0, promise_with_resolvers)
PROMISE_SYMBOL_GETTER(promise_constructor, species, promise_species)

ASYNC_DISPOSABLE_METHOD(use, 1, async_disposable_stack_use)
ASYNC_DISPOSABLE_METHOD(disposeAsync, 0, async_disposable_stack_dispose)
ASYNC_DISPOSABLE_METHOD(adopt, 2, async_disposable_stack_adopt)
ASYNC_DISPOSABLE_METHOD(defer, 1, async_disposable_stack_defer)
ASYNC_DISPOSABLE_METHOD(move, 0, async_disposable_stack_move)

HOST_METHOD(timeout_prototype, ref, 0, timer_ref)
HOST_METHOD(timeout_prototype, unref, 0, timer_unref)
HOST_METHOD(timeout_prototype, hasRef, 0, timer_has_ref)
HOST_METHOD(immediate_prototype, ref, 0, timer_ref)
HOST_METHOD(immediate_prototype, unref, 0, timer_unref)
HOST_METHOD(immediate_prototype, hasRef, 0, timer_has_ref)
HOST_METHOD(timeout_prototype, refresh, 0, timer_refresh)
HOST_METHOD(timeout_prototype, close, 0, timer_close)
HOST_METHOD(host_process, on, 2, node_event_addListener)
HOST_ALIAS(host_process, addListener, on)
HOST_METHOD(host_process, once, 2, node_event_once)
HOST_METHOD(host_process, prependListener, 2, node_event_prependListener)
HOST_METHOD(host_process, prependOnceListener, 2, node_event_prependOnceListener)
HOST_METHOD(host_process, removeListener, 2, node_event_removeListener)
HOST_ALIAS(host_process, off, removeListener)
HOST_METHOD(host_process, removeAllListeners, 1, node_event_removeAllListeners)
HOST_METHOD(host_process, emit, 1, node_event_emit)
HOST_METHOD(host_process, setMaxListeners, 1, node_event_setMaxListeners)
HOST_METHOD(host_process, getMaxListeners, 0, node_event_getMaxListeners)
HOST_METHOD(host_process, listeners, 1, node_event_listeners)
HOST_METHOD(host_process, rawListeners, 1, node_event_rawListeners)
HOST_METHOD(host_process, listenerCount, 2, node_event_listenerCount)
HOST_METHOD(host_process, eventNames, 0, node_event_eventNames)
HOST_SYMBOL_METHOD(timeout_prototype, dispose, 0, timer_dispose)
HOST_SYMBOL_METHOD(immediate_prototype, dispose, 0, timer_dispose)
HOST_SYMBOL_METHOD(timeout_prototype, toPrimitive, 0, timer_primitive)
HOST_EXPORT(host_process, exit, 1, process_exit)
HOST_EXPORT(host_process, nextTick, 1, process_next_tick)
HOST_ACCESSOR(host_process, exitCode, process_get_exit_code, process_set_exit_code)

// Native entry, materialization and compiler specialization share this order.
// CONSOLE(name, formatter, inspected_args, effects, specialization)
CONSOLE(log, LOG, All, WriteStream, PrimitiveLine)
CONSOLE(info, LOG, All, WriteStream, PrimitiveLine)
CONSOLE(debug, LOG, All, WriteStream, PrimitiveLine)
CONSOLE(error, ERROR, All, WriteStream, PrimitiveLine)
CONSOLE(warn, ERROR, All, WriteStream, PrimitiveLine)
CONSOLE(assert, ASSERT, AfterFirst, WriteStream, PrimitiveLine)
CONSOLE(group, GROUP, All, WriteStreamAndState, PrimitiveLine)
CONSOLE(groupCollapsed, GROUP, All, WriteStreamAndState, PrimitiveLine)
CONSOLE(groupEnd, GROUP_END, None, WriteState, Direct)
CONSOLE(count, COUNT, First, ReadWriteStateAndStream, Direct)
CONSOLE(countReset, COUNT_RESET, First, ReadWriteStateAndStream, Direct)
CONSOLE(dir, DIR, All, WriteStream, Direct)

// Realm properties whose values exist before the constructors are installed.
REALM_VALUE(globalThis, global, WRITABLE | CONFIGURABLE)
REALM_VALUE(global, global, DATA_PROPERTY)
REALM_CONSTANT(undefined, TSV_UNDEFINED)
REALM_CONSTANT(Infinity, from_d(INFINITY))
REALM_CONSTANT(NaN, from_d(NAN))

// CONSTRUCTOR(name, arity, handler, construct_handler, effects)
CONSTRUCTOR(Object, 1, object_call, object_call, CoerceOrAllocate)
CONSTRUCTOR(Boolean, 1, boolean_call, primitive_construct, PureOrAllocate)
CONSTRUCTOR(Number, 1, number_call, primitive_construct, CoerceOrAllocate)
CONSTRUCTOR(String, 1, string_call, string_construct, CoerceOrAllocate)
CONSTRUCTOR(Symbol, 0, symbol_call, symbol_call, CoerceOrAllocate)
CONSTRUCTOR(RegExp, 2, rx_constructor, rx_constructor, CompiledMatcher)
CONSTRUCTOR(BigInt, 1, bigint_call, bigint_call, CoerceOrAllocate)

CONSTRUCTOR(Map, 0, map_constructor, map_constructor, ReadOrCall)
CONSTRUCTOR(Set, 0, set_constructor, set_constructor, ReadOrCall)
CONSTRUCTOR(WeakMap, 0, weak_map_constructor, weak_map_constructor, ReadOrCall)
CONSTRUCTOR(WeakSet, 0, weak_set_constructor, weak_set_constructor, ReadOrCall)
CONSTRUCTOR(WeakRef, 1, weak_ref_constructor, weak_ref_constructor, ReadOrAllocate)
CONSTRUCTOR(FinalizationRegistry, 1, finalization_registry_constructor, finalization_registry_constructor, ReadOrAllocate)

CONSTRUCTOR(ArrayBuffer, 1, call_ArrayBuffer, array_buffer_construct, ReadWriteOrCall)
CONSTRUCTOR(SharedArrayBuffer, 1, call_SharedArrayBuffer, shared_buffer_construct, ReadWriteOrCall)
CONSTRUCTOR(DataView, 1, call_DataView, data_view_construct, ReadWriteOrCall)
#define TYPED_ARRAY_INTRINSIC(name, kind, shift) CONSTRUCTOR(name, 3, call_##name, construct_##name, ReadWriteOrCall)
#include "tsllvm_typed_array_intrinsics.def"

NAMESPACE(JSON)


// MATH_METHOD(name, arity, argument policy, numeric entry, scalar lowering)
MATH_METHOD(abs, 1, Unary, fabs, "llvm.fabs")
MATH_METHOD(acos, 1, Unary, fdlibm_acos, "")
MATH_METHOD(acosh, 1, Unary, fdlibm_acosh, "")
MATH_METHOD(asin, 1, Unary, fdlibm_asin, "")
MATH_METHOD(asinh, 1, Unary, fdlibm_asinh, "")
MATH_METHOD(atan, 1, Unary, fdlibm_atan, "")
MATH_METHOD(atanh, 1, Unary, fdlibm_atanh, "")
MATH_METHOD(atan2, 2, Binary, fdlibm_atan2, "")
MATH_METHOD(ceil, 1, Unary, ceil, "llvm.ceil")
MATH_METHOD(cbrt, 1, Unary, fdlibm_cbrt, "")
MATH_METHOD(expm1, 1, Unary, fdlibm_expm1, "")
MATH_METHOD(clz32, 1, Unary, math_clz32, "clz32")
MATH_METHOD(cos, 1, Unary, fdlibm_cos, "")
MATH_METHOD(cosh, 1, Unary, fdlibm_cosh, "")
MATH_METHOD(exp, 1, Unary, fdlibm_exp, "")
MATH_METHOD(floor, 1, Unary, floor, "llvm.floor")
MATH_METHOD(f16round, 1, Unary, math_f16round, "")
MATH_METHOD(fround, 1, Unary, math_fround, "fround")
MATH_METHOD(hypot, 2, Variadic, math_hypot, "")
MATH_METHOD(imul, 2, Binary, math_imul, "imul")
MATH_METHOD(log, 1, Unary, fdlibm_log, "")
MATH_METHOD(log1p, 1, Unary, fdlibm_log1p, "")
MATH_METHOD(log2, 1, Unary, fdlibm_log2, "")
MATH_METHOD(log10, 1, Unary, fdlibm_log10, "")
MATH_METHOD(max, 2, Variadic, math_max, "llvm.maximum")
MATH_METHOD(min, 2, Variadic, math_min, "llvm.minimum")
MATH_METHOD(pow, 2, Binary, js_pow, "")
MATH_METHOD(random, 0, Random, math_random, "")
MATH_METHOD(round, 1, Unary, math_round, "round")
MATH_METHOD(sign, 1, Unary, math_sign, "sign")
MATH_METHOD(sin, 1, Unary, fdlibm_sin, "")
MATH_METHOD(sinh, 1, Unary, fdlibm_sinh, "")
MATH_METHOD(sqrt, 1, Unary, sqrt, "llvm.sqrt")
MATH_METHOD(tan, 1, Unary, fdlibm_tan, "")
MATH_METHOD(tanh, 1, Unary, fdlibm_tanh, "")
MATH_METHOD(trunc, 1, Unary, trunc, "llvm.trunc")

MATH_CONSTANT(E, 0x1.5bf0a8b145769p+1)
MATH_CONSTANT(LN10, 0x1.26bb1bbb55516p+1)
MATH_CONSTANT(LN2, 0x1.62e42fefa39efp-1)
MATH_CONSTANT(LOG10E, 0x1.bcb7b1526e50ep-2)
MATH_CONSTANT(LOG2E, 0x1.71547652b82fep+0)
MATH_CONSTANT(PI, 0x1.921fb54442d18p+1)
MATH_CONSTANT(SQRT1_2, 0x1.6a09e667f3bcdp-1)
MATH_CONSTANT(SQRT2, 0x1.6a09e667f3bcdp+0)

// NUMBER_GLOBAL(name, native entry)
NUMBER_GLOBAL(isFinite, global_is_finite)
NUMBER_GLOBAL(isNaN, global_is_nan)


// GLOBAL_METHOD(owner, name, arity, handler, effects)
GLOBAL_METHOD(JSON, parse, 2, json_parse, ReadOrCall)
GLOBAL_METHOD(JSON, stringify, 3, json_stringify, ReadOrCall)
GLOBAL_METHOD(JSON, rawJSON, 1, json_raw, CoerceOrAllocate)
GLOBAL_METHOD(JSON, isRawJSON, 1, json_is_raw, Pure)
INTERNAL(json_stringify_record, json_stringify_record)
CONSTRUCTOR(Function, 1, dynamic_function, dynamic_function, CompiledSource)

// METHOD(owner, name, arity, handler, effects)
METHOD(Map, groupBy, 2, map_group_by, ReadOrCall)
SYMBOL_GETTER(Map, species, collection_species, Pure)
METHOD(MapPrototype, get, 1, map_get, ReadOrThrow)
METHOD(MapPrototype, set, 2, map_set, ReadOrThrow)
METHOD(MapPrototype, has, 1, map_has, ReadOrThrow)
METHOD(MapPrototype, delete, 1, map_delete, ReadOrThrow)
METHOD(MapPrototype, clear, 0, map_clear, ReadOrThrow)
METHOD(MapPrototype, entries, 0, map_entries, ReadOrAllocate)
METHOD(MapPrototype, forEach, 1, map_for_each, ReadOrCall)
METHOD(MapPrototype, keys, 0, map_keys, ReadOrAllocate)
GETTER(MapPrototype, size, map_size, ReadOrThrow)
METHOD(MapPrototype, values, 0, map_values, ReadOrAllocate)
METHOD(MapPrototype, getOrInsert, 2, map_get_or_insert, ReadOrThrow)
METHOD(MapPrototype, getOrInsertComputed, 2, map_get_or_insert_computed, ReadOrCall)
METHOD(MapIteratorPrototype, next, 0, map_iterator_next, ReadOrAllocate)
INTRINSIC_TAG(MapPrototype, "Map")
SYMBOL_ALIAS(MapPrototype, iterator, entries)
INTRINSIC_TAG(MapIteratorPrototype, "Map Iterator")
SYMBOL_GETTER(Set, species, collection_species, Pure)
METHOD(SetPrototype, has, 1, set_has, ReadOrThrow)
METHOD(SetPrototype, add, 1, set_add, ReadOrThrow)
METHOD(SetPrototype, delete, 1, set_delete, ReadOrThrow)
METHOD(SetPrototype, difference, 1, set_difference, ReadOrCall)
METHOD(SetPrototype, clear, 0, set_clear, ReadOrThrow)
METHOD(SetPrototype, entries, 0, set_entries, ReadOrAllocate)
METHOD(SetPrototype, forEach, 1, set_for_each, ReadOrCall)
METHOD(SetPrototype, intersection, 1, set_intersection, ReadOrCall)
METHOD(SetPrototype, isSubsetOf, 1, set_is_subset_of, ReadOrCall)
METHOD(SetPrototype, isSupersetOf, 1, set_is_superset_of, ReadOrCall)
METHOD(SetPrototype, isDisjointFrom, 1, set_is_disjoint_from, ReadOrCall)
GETTER(SetPrototype, size, set_size, ReadOrThrow)
METHOD(SetPrototype, symmetricDifference, 1, set_symmetric_difference, ReadOrCall)
METHOD(SetPrototype, union, 1, set_union, ReadOrCall)
METHOD(SetPrototype, values, 0, set_values, ReadOrAllocate)
ALIAS(SetPrototype, keys, values)
METHOD(SetIteratorPrototype, next, 0, set_iterator_next, ReadOrAllocate)
INTRINSIC_TAG(SetPrototype, "Set")
SYMBOL_ALIAS(SetPrototype, iterator, values)
INTRINSIC_TAG(SetIteratorPrototype, "Set Iterator")
METHOD(WeakMapPrototype, delete, 1, weak_map_delete, ReadOrThrow)
METHOD(WeakMapPrototype, get, 1, weak_map_get, ReadOrThrow)
METHOD(WeakMapPrototype, set, 2, weak_map_set, ReadOrThrow)
METHOD(WeakMapPrototype, has, 1, weak_map_has, ReadOrThrow)
METHOD(WeakMapPrototype, getOrInsert, 2, weak_map_get_or_insert, ReadOrThrow)
METHOD(WeakMapPrototype, getOrInsertComputed, 2, weak_map_get_or_insert_computed, ReadOrCall)
METHOD(WeakSetPrototype, delete, 1, weak_set_delete, ReadOrThrow)
METHOD(WeakSetPrototype, has, 1, weak_set_has, ReadOrThrow)
METHOD(WeakSetPrototype, add, 1, weak_set_add, ReadOrThrow)
METHOD(WeakRefPrototype, deref, 0, weak_ref_deref, ReadOrThrow)
METHOD(FinalizationRegistryPrototype, register, 2, finalization_register, ReadOrThrow)
METHOD(FinalizationRegistryPrototype, unregister, 1, finalization_unregister, ReadOrThrow)
INTRINSIC_TAG(WeakMapPrototype, "WeakMap")
INTRINSIC_TAG(WeakSetPrototype, "WeakSet")
INTRINSIC_TAG(WeakRefPrototype, "WeakRef")
INTRINSIC_TAG(FinalizationRegistryPrototype, "FinalizationRegistry")

METHOD(Object, assign, 2, object_assign, ReadWriteOrCall)
METHOD(Object, create, 2, object_create, ReadOrCall)
METHOD(Object, defineProperty, 3, object_define_property, ReadWriteOrCall)
METHOD(Object, defineProperties, 2, object_define_properties, ReadWriteOrCall)
METHOD(Object, entries, 1, object_entries, ReadOrCall)
METHOD(Object, freeze, 1, object_freeze, ReadWriteOrCall)
METHOD(Object, fromEntries, 1, object_from_entries, ReadOrCall)
METHOD(Object, getOwnPropertyDescriptor, 2, object_descriptor, ReadOrCall)
METHOD(Object, getOwnPropertyNames, 1, object_property_names, ReadOrCall)
METHOD(Object, getOwnPropertySymbols, 1, object_property_symbols, ReadOrCall)
METHOD(Object, getOwnPropertyDescriptors, 1, object_descriptors, ReadOrCall)
METHOD(Object, getPrototypeOf, 1, object_get_prototype, ReadOrCall)
METHOD(Object, groupBy, 2, object_group_by, ReadOrCall)
METHOD(Object, hasOwn, 2, object_has_own, ReadOrCall)
METHOD(Object, is, 2, object_is, Pure)
METHOD(Object, isExtensible, 1, object_is_extensible, ReadOrCall)
METHOD(Object, isFrozen, 1, object_is_frozen, ReadOrCall)
METHOD(Object, isSealed, 1, object_is_sealed, ReadOrCall)
METHOD(Object, keys, 1, object_keys, ReadOrCall)
METHOD(Object, preventExtensions, 1, object_prevent_extensions, ReadWriteOrCall)
METHOD(Object, seal, 1, object_seal, ReadWriteOrCall)
METHOD(Object, setPrototypeOf, 2, object_set_prototype, ReadWriteOrCall)
METHOD(Object, values, 1, object_values, ReadOrCall)
METHOD(ObjectPrototype, __defineGetter__, 2, object_define_getter, ReadWriteOrCall)
METHOD(ObjectPrototype, __defineSetter__, 2, object_define_setter, ReadWriteOrCall)
METHOD(ObjectPrototype, hasOwnProperty, 1, object_has_own_property, ReadOrCall)
METHOD(ObjectPrototype, __lookupGetter__, 1, object_lookup_getter, ReadOrCall)
METHOD(ObjectPrototype, __lookupSetter__, 1, object_lookup_setter, ReadOrCall)
METHOD(ObjectPrototype, isPrototypeOf, 1, object_is_prototype, ReadOrCall)
METHOD(ObjectPrototype, propertyIsEnumerable, 1, object_is_enumerable, ReadOrCall)
METHOD(ObjectPrototype, toString, 0, object_tostring, ReadOrCall)
#ifndef TSLLVM_CONSOLE_COMPILER
METHOD(ObjectPrototype, toLocaleString, 0, object_to_locale_string, ReadOrCall)
#endif
METHOD(ObjectPrototype, valueOf, 0, object_valueof, ReadOrAllocate)
METHOD(FunctionPrototype, toString, 0, function_tostring, ReadOrThrow)
METHOD(FunctionPrototype, apply, 2, function_apply, UnknownCall)
METHOD(FunctionPrototype, bind, 1, function_bind, ReadOrCall)
METHOD(FunctionPrototype, call, 1, function_call, UnknownCall)
SYMBOL_METHOD(FunctionPrototype, hasInstance, 1, function_has_instance, ReadOrCall, 0)
METHOD(BooleanPrototype, toString, 0, boolean_string, ReadOrThrow)
METHOD(BooleanPrototype, valueOf, 0, boolean_value, ReadOrThrow)
METHOD(NumberPrototype, toString, 1, number_string, ReadOrCall)
METHOD(NumberPrototype, toFixed, 1, number_fixed, ReadOrCall)
METHOD(NumberPrototype, toPrecision, 1, number_precision, ReadOrCall)
METHOD(NumberPrototype, toExponential, 1, number_exponential, ReadOrCall)
#ifndef TSLLVM_CONSOLE_COMPILER
METHOD(NumberPrototype, toLocaleString, 0, number_locale_string, ReadOrCall)
#endif
METHOD(NumberPrototype, valueOf, 0, number_value, ReadOrThrow)
METHOD(Number, parseInt, 2, number_parse_int, ReadOrCall)
METHOD(Number, parseFloat, 1, number_parse_float, ReadOrCall)
METHOD(Number, isFinite, 1, number_is_finite, Pure)
METHOD(Number, isInteger, 1, number_is_integer, Pure)
METHOD(Number, isNaN, 1, number_is_nan, Pure)
METHOD(Number, isSafeInteger, 1, number_is_safe_integer, Pure)
NUMBER_CONSTANT(EPSILON, 0x1p-52)
NUMBER_CONSTANT(MAX_SAFE_INTEGER, 9007199254740991.0)
NUMBER_CONSTANT(MIN_SAFE_INTEGER, -9007199254740991.0)
NUMBER_CONSTANT(MAX_VALUE, 0x1.fffffffffffffp1023)
NUMBER_CONSTANT(MIN_VALUE, 0x1p-1074)
NUMBER_CONSTANT(NaN, NAN)
NUMBER_CONSTANT(NEGATIVE_INFINITY, -INFINITY)
NUMBER_CONSTANT(POSITIVE_INFINITY, INFINITY)
METHOD(StringPrototype, toString, 0, string_value, ReadOrThrow)
METHOD(StringPrototype, valueOf, 0, string_value, ReadOrThrow)
#ifndef TSLLVM_CONSOLE_COMPILER
METHOD(StringPrototype, localeCompare, 1, string_locale_compare, ReadOrCall)
#endif
#define STRING_HTML(name, arity, tag, attr) METHOD(StringPrototype, name, arity, string_html_##name, ReadOrCall)
#include "tsllvm_string_html.def"
METHOD(StringPrototype, at, 1, string_at, ReadOrCall)
METHOD(StringPrototype, charAt, 1, string_char_at, ReadOrCall)
METHOD(StringPrototype, charCodeAt, 1, string_char_code_at, ReadOrCall)
METHOD(StringPrototype, codePointAt, 1, string_code_point_at, ReadOrCall)
METHOD(StringPrototype, concat, 1, string_concat, ReadOrCall)
METHOD(StringPrototype, endsWith, 1, string_ends_with, ReadOrCall)
METHOD(StringPrototype, includes, 1, string_includes, ReadOrCall)
METHOD(StringPrototype, isWellFormed, 0, string_is_well_formed, ReadOrCall)
METHOD(StringPrototype, indexOf, 1, string_index_of, ReadOrCall)
METHOD(StringPrototype, lastIndexOf, 1, string_last_index_of, ReadOrCall)
METHOD(StringPrototype, padEnd, 1, string_pad_end, ReadOrCall)
METHOD(StringPrototype, padStart, 1, string_pad_start, ReadOrCall)
METHOD(StringPrototype, repeat, 1, string_repeat, ReadOrCall)
METHOD(StringPrototype, slice, 2, string_range_slice, ReadOrCall)
METHOD(StringPrototype, match, 1, string_match, ReadOrCall)
METHOD(StringPrototype, matchAll, 1, string_match_all, ReadOrCall)
METHOD(StringPrototype, replace, 2, string_replace, ReadOrCall)
METHOD(StringPrototype, replaceAll, 2, string_replace_all, ReadOrCall)
METHOD(StringPrototype, search, 1, string_regex_search, ReadOrCall)
METHOD(StringPrototype, split, 2, string_split, ReadOrCall)
METHOD(StringPrototype, startsWith, 1, string_starts_with, ReadOrCall)
METHOD(StringPrototype, substr, 2, string_substr, ReadOrCall)
METHOD(StringPrototype, substring, 2, string_substring, ReadOrCall)
OPTIONAL_METHOD(StringPrototype, normalize, 0, string_normalize, ReadOrCall,
                NORMALIZATION_AVAILABLE)
METHOD(StringPrototype, toLowerCase, 0, string_lower, ReadOrCall)
METHOD(StringPrototype, toUpperCase, 0, string_upper, ReadOrCall)
#ifndef TSLLVM_CONSOLE_COMPILER
METHOD(StringPrototype, toLocaleUpperCase, 0, string_locale_upper, ReadOrCall)
#endif
METHOD(StringPrototype, toWellFormed, 0, string_to_well_formed, ReadOrCall)
METHOD(StringPrototype, trim, 0, string_trim, ReadOrCall)
METHOD(StringPrototype, trimStart, 0, string_trim_start, ReadOrCall)
METHOD(StringPrototype, trimEnd, 0, string_trim_end, ReadOrCall)
ALIAS(StringPrototype, trimLeft, trimStart)
ALIAS(StringPrototype, trimRight, trimEnd)
SYMBOL_METHOD(StringPrototype, iterator, 0, string_iterator, ReadOrAllocate, WRITABLE | CONFIGURABLE)
METHOD(Symbol, for, 1, symbol_for, ReadWriteOrCall)
METHOD(Symbol, keyFor, 1, symbol_key_for, ReadOrThrow)
METHOD(SymbolPrototype, toString, 0, symbol_to_string, ReadOrThrow)
METHOD(SymbolPrototype, valueOf, 0, symbol_value, ReadOrThrow)
GETTER(SymbolPrototype, description, symbol_description, ReadOrAllocate)
SYMBOL_METHOD(SymbolPrototype, toPrimitive, 1, symbol_value, ReadOrThrow, CONFIGURABLE)
INTRINSIC_TAG(SymbolPrototype, "Symbol")
METHOD(RegExp, escape, 1, regexp_escape, ReadOrThrow)
METHOD(RegExpPrototype, exec, 1, rx_exec, ReadWriteOrCall)
METHOD(RegExpPrototype, test, 1, rx_test, ReadWriteOrCall)
METHOD(RegExpPrototype, toString, 0, rx_to_string, ReadOrCall)
GETTER(RegExpPrototype, source, rx_get_source, ReadOrThrow)
GETTER(RegExpPrototype, flags, rx_get_flags, ReadOrCall)
GETTER(RegExpPrototype, hasIndices, rx_hasIndices, ReadOrThrow)
GETTER(RegExpPrototype, global, rx_global, ReadOrThrow)
GETTER(RegExpPrototype, ignoreCase, rx_ignoreCase, ReadOrThrow)
GETTER(RegExpPrototype, multiline, rx_multiline, ReadOrThrow)
GETTER(RegExpPrototype, dotAll, rx_dotAll, ReadOrThrow)
GETTER(RegExpPrototype, unicode, rx_unicode, ReadOrThrow)
GETTER(RegExpPrototype, unicodeSets, rx_unicodeSets, ReadOrThrow)
GETTER(RegExpPrototype, sticky, rx_sticky, ReadOrThrow)
SYMBOL_GETTER(RegExp, species, rx_species, Pure)
SYMBOL_METHOD(RegExpPrototype, match, 1, rx_match, ReadWriteOrCall, WRITABLE | CONFIGURABLE)
SYMBOL_METHOD(RegExpPrototype, matchAll, 1, rx_match_all, ReadWriteOrCall, WRITABLE | CONFIGURABLE)
SYMBOL_METHOD(RegExpPrototype, replace, 2, rx_replace, ReadWriteOrCall, WRITABLE | CONFIGURABLE)
SYMBOL_METHOD(RegExpPrototype, search, 1, rx_search, ReadWriteOrCall, WRITABLE | CONFIGURABLE)
SYMBOL_METHOD(RegExpPrototype, split, 2, rx_split, ReadWriteOrCall, WRITABLE | CONFIGURABLE)
SYMBOL_METHOD(IteratorPrototype, iterator, 0, iterator_identity, Pure, WRITABLE | CONFIGURABLE)
NATIVE_ITERATOR_PROTOTYPE(array_iterator_prototype, "Array Iterator", array_next)
NATIVE_ITERATOR_PROTOTYPE(string_iterator_prototype, "String Iterator", string_next)
METHOD(RegExpStringIteratorPrototype, next, 0, rx_iterator_next, ReadWriteOrCall)
INTRINSIC_TAG(RegExpStringIteratorPrototype, "RegExp String Iterator")

METHOD(BigInt, asIntN, 2, bigint_as_int_n, CoerceOrAllocate)
METHOD(BigInt, asUintN, 2, bigint_as_uint_n, CoerceOrAllocate)
METHOD(BigIntPrototype, toString, 0, bigint_to_string, ReadOrCall)
#ifndef TSLLVM_CONSOLE_COMPILER
METHOD(BigIntPrototype, toLocaleString, 0, bigint_locale_string, ReadOrCall)
#endif
METHOD(BigIntPrototype, valueOf, 0, bigint_value_of, ReadOrThrow)
INTRINSIC_TAG(BigIntPrototype, "BigInt")
METHOD(ArrayBuffer, isView, 1, array_buffer_is_view, ReadWriteOrCall)
SYMBOL_GETTER(ArrayBuffer, species, binary_species_get, Pure)
GETTER(ArrayBufferPrototype, byteLength, ab_byte_length, ReadOrCall)
GETTER(ArrayBufferPrototype, maxByteLength, ab_max_length, ReadOrCall)
GETTER(ArrayBufferPrototype, resizable, ab_resizable, ReadOrCall)
INTRINSIC_TAG(ArrayBufferPrototype, "ArrayBuffer")
METHOD(ArrayBufferPrototype, slice, 2, array_buffer_slice, ReadWriteOrCall)
SYMBOL_GETTER(SharedArrayBuffer, species, binary_species_get, Pure)
GETTER(SharedArrayBufferPrototype, byteLength, sab_byte_length, ReadOrCall)
GETTER(SharedArrayBufferPrototype, maxByteLength, sab_max_length, ReadOrCall)
GETTER(SharedArrayBufferPrototype, growable, sab_growable, ReadOrCall)
INTRINSIC_TAG(SharedArrayBufferPrototype, "SharedArrayBuffer")
METHOD(SharedArrayBufferPrototype, slice, 2, shared_buffer_slice, ReadWriteOrCall)
METHOD(ArrayBufferPrototype, resize, 1, array_buffer_resize, ReadWriteOrCall)
METHOD(ArrayBufferPrototype, transfer, 0, array_buffer_transfer, ReadWriteOrCall)
METHOD(ArrayBufferPrototype, transferToFixedLength, 0, array_buffer_transfer_fixed, ReadWriteOrCall)
GETTER(ArrayBufferPrototype, detached, ab_detached, ReadOrCall)
METHOD(SharedArrayBufferPrototype, grow, 1, shared_buffer_grow, ReadWriteOrCall)
GETTER(DataViewPrototype, buffer, dv_buffer, ReadOrCall)
GETTER(DataViewPrototype, byteLength, dv_byte_length, ReadOrCall)
GETTER(DataViewPrototype, byteOffset, dv_byte_offset, ReadOrCall)
INTRINSIC_TAG(DataViewPrototype, "DataView")
METHOD(DataViewPrototype, getInt8, 1, dv_get_Int8, ReadWriteOrCall)
METHOD(DataViewPrototype, setInt8, 2, dv_set_Int8, ReadWriteOrCall)
METHOD(DataViewPrototype, getUint8, 1, dv_get_Uint8, ReadWriteOrCall)
METHOD(DataViewPrototype, setUint8, 2, dv_set_Uint8, ReadWriteOrCall)
METHOD(DataViewPrototype, getInt16, 1, dv_get_Int16, ReadWriteOrCall)
METHOD(DataViewPrototype, setInt16, 2, dv_set_Int16, ReadWriteOrCall)
METHOD(DataViewPrototype, getUint16, 1, dv_get_Uint16, ReadWriteOrCall)
METHOD(DataViewPrototype, setUint16, 2, dv_set_Uint16, ReadWriteOrCall)
METHOD(DataViewPrototype, getInt32, 1, dv_get_Int32, ReadWriteOrCall)
METHOD(DataViewPrototype, setInt32, 2, dv_set_Int32, ReadWriteOrCall)
METHOD(DataViewPrototype, getUint32, 1, dv_get_Uint32, ReadWriteOrCall)
METHOD(DataViewPrototype, setUint32, 2, dv_set_Uint32, ReadWriteOrCall)
METHOD(DataViewPrototype, getFloat16, 1, dv_get_Float16, ReadWriteOrCall)
METHOD(DataViewPrototype, setFloat16, 2, dv_set_Float16, ReadWriteOrCall)
METHOD(DataViewPrototype, getFloat32, 1, dv_get_Float32, ReadWriteOrCall)
METHOD(DataViewPrototype, setFloat32, 2, dv_set_Float32, ReadWriteOrCall)
METHOD(DataViewPrototype, getFloat64, 1, dv_get_Float64, ReadWriteOrCall)
METHOD(DataViewPrototype, setFloat64, 2, dv_set_Float64, ReadWriteOrCall)
METHOD(DataViewPrototype, getBigInt64, 1, dv_get_BigInt64, ReadWriteOrCall)
METHOD(DataViewPrototype, setBigInt64, 2, dv_set_BigInt64, ReadWriteOrCall)
METHOD(DataViewPrototype, getBigUint64, 1, dv_get_BigUint64, ReadWriteOrCall)
METHOD(DataViewPrototype, setBigUint64, 2, dv_set_BigUint64, ReadWriteOrCall)
METHOD(TypedArray, of, 0, ta_of, ReadWriteOrCall)
METHOD(TypedArray, from, 1, ta_from, ReadWriteOrCall)
SYMBOL_GETTER(TypedArray, species, binary_species_get, Pure)
GETTER(TypedArrayPrototype, buffer, ta_buffer, ReadOrCall)
GETTER(TypedArrayPrototype, byteLength, ta_byte_length, ReadOrCall)
GETTER(TypedArrayPrototype, byteOffset, ta_byte_offset, ReadOrCall)
GETTER(TypedArrayPrototype, length, ta_length, ReadOrCall)
METHOD(TypedArrayPrototype, entries, 0, ta_entries, ReadWriteOrCall)
METHOD(TypedArrayPrototype, keys, 0, ta_keys, ReadWriteOrCall)
METHOD(TypedArrayPrototype, values, 0, ta_values, ReadWriteOrCall)
SYMBOL_ALIAS(TypedArrayPrototype, iterator, values)
METHOD(TypedArrayPrototype, at, 1, ta_at, ReadWriteOrCall)
METHOD(TypedArrayPrototype, copyWithin, 2, ta_copy_within, ReadWriteOrCall)
METHOD(TypedArrayPrototype, every, 1, ta_every, ReadWriteOrCall)
METHOD(TypedArrayPrototype, fill, 1, ta_fill, ReadWriteOrCall)
METHOD(TypedArrayPrototype, filter, 1, ta_filter, ReadWriteOrCall)
METHOD(TypedArrayPrototype, find, 1, ta_find, ReadWriteOrCall)
METHOD(TypedArrayPrototype, findIndex, 1, ta_find_index, ReadWriteOrCall)
METHOD(TypedArrayPrototype, findLast, 1, ta_find_last, ReadWriteOrCall)
METHOD(TypedArrayPrototype, findLastIndex, 1, ta_find_last_index, ReadWriteOrCall)
METHOD(TypedArrayPrototype, forEach, 1, ta_for_each, ReadWriteOrCall)
METHOD(TypedArrayPrototype, includes, 1, ta_includes, ReadWriteOrCall)
METHOD(TypedArrayPrototype, indexOf, 1, ta_index_of, ReadWriteOrCall)
METHOD(TypedArrayPrototype, join, 1, ta_join, ReadWriteOrCall)
#ifndef TSLLVM_CONSOLE_COMPILER
METHOD(TypedArrayPrototype, toLocaleString, 0, typed_array_to_locale_string, ReadOrCall)
#endif
METHOD(TypedArrayPrototype, lastIndexOf, 1, ta_last_index_of, ReadWriteOrCall)
METHOD(TypedArrayPrototype, map, 1, ta_map, ReadWriteOrCall)
METHOD(TypedArrayPrototype, reverse, 0, ta_reverse, ReadWriteOrCall)
METHOD(TypedArrayPrototype, reduce, 1, ta_reduce, ReadWriteOrCall)
METHOD(TypedArrayPrototype, reduceRight, 1, ta_reduce_right, ReadWriteOrCall)
METHOD(TypedArrayPrototype, set, 1, ta_set, ReadWriteOrCall)
METHOD(TypedArrayPrototype, slice, 2, ta_slice, ReadWriteOrCall)
METHOD(TypedArrayPrototype, some, 1, ta_some, ReadWriteOrCall)
METHOD(TypedArrayPrototype, sort, 1, ta_sort, ReadWriteOrCall)
METHOD(TypedArrayPrototype, subarray, 2, ta_subarray, ReadWriteOrCall)
METHOD(TypedArrayPrototype, toReversed, 0, ta_to_reversed, ReadWriteOrCall)
METHOD(TypedArrayPrototype, toSorted, 1, ta_to_sorted, ReadWriteOrCall)
METHOD(TypedArrayPrototype, with, 2, ta_with, ReadWriteOrCall)
SYMBOL_GETTER(TypedArrayPrototype, toStringTag, ta_tag, ReadOrCall)

METHOD(Uint8Array, fromBase64, 1, u8_fromBase64, ReadWriteOrCall)
METHOD(Uint8Array, fromHex, 1, u8_fromHex, ReadWriteOrCall)
METHOD(Uint8ArrayPrototype, toBase64, 0, u8_toBase64, ReadWriteOrCall)
METHOD(Uint8ArrayPrototype, setFromBase64, 1, u8_setFromBase64, ReadWriteOrCall)
METHOD(Uint8ArrayPrototype, toHex, 0, u8_toHex, ReadWriteOrCall)
METHOD(Uint8ArrayPrototype, setFromHex, 1, u8_setFromHex, ReadWriteOrCall)

CONSTRUCTOR(Date, 7, date_call, date_construct, ReadWriteOrCall)
GLOBAL_METHOD(Date, now, 0, date_now, ReadOrCall)
GLOBAL_METHOD(Date, parse, 1, date_parse, ReadOrCall)
GLOBAL_METHOD(Date, UTC, 7, date_utc, ReadOrCall)
METHOD(DatePrototype, toString, 0, date_toString, ReadOrThrow)
METHOD(DatePrototype, toDateString, 0, date_toDateString, ReadOrThrow)
METHOD(DatePrototype, toTimeString, 0, date_toTimeString, ReadOrThrow)
METHOD(DatePrototype, toISOString, 0, date_toISOString, ReadOrThrow)
METHOD(DatePrototype, toUTCString, 0, date_toUTCString, ReadOrThrow)
ALIAS(DatePrototype, toGMTString, toUTCString)
METHOD(DatePrototype, getDate, 0, date_getDate, ReadOrThrow)
METHOD(DatePrototype, setDate, 1, date_setDate, ReadWriteOrCall)
METHOD(DatePrototype, getDay, 0, date_getDay, ReadOrThrow)
METHOD(DatePrototype, getFullYear, 0, date_getFullYear, ReadOrThrow)
METHOD(DatePrototype, setFullYear, 3, date_setFullYear, ReadWriteOrCall)
METHOD(DatePrototype, getHours, 0, date_getHours, ReadOrThrow)
METHOD(DatePrototype, setHours, 4, date_setHours, ReadWriteOrCall)
METHOD(DatePrototype, getMilliseconds, 0, date_getMilliseconds, ReadOrThrow)
METHOD(DatePrototype, setMilliseconds, 1, date_setMilliseconds, ReadWriteOrCall)
METHOD(DatePrototype, getMinutes, 0, date_getMinutes, ReadOrThrow)
METHOD(DatePrototype, setMinutes, 3, date_setMinutes, ReadWriteOrCall)
METHOD(DatePrototype, getMonth, 0, date_getMonth, ReadOrThrow)
METHOD(DatePrototype, setMonth, 2, date_setMonth, ReadWriteOrCall)
METHOD(DatePrototype, getSeconds, 0, date_getSeconds, ReadOrThrow)
METHOD(DatePrototype, setSeconds, 2, date_setSeconds, ReadWriteOrCall)
METHOD(DatePrototype, getTime, 0, date_getTime, ReadOrThrow)
METHOD(DatePrototype, setTime, 1, date_setTime, ReadWriteOrCall)
METHOD(DatePrototype, getTimezoneOffset, 0, date_getTimezoneOffset, ReadOrThrow)
METHOD(DatePrototype, getUTCDate, 0, date_getUTCDate, ReadOrThrow)
METHOD(DatePrototype, setUTCDate, 1, date_setUTCDate, ReadWriteOrCall)
METHOD(DatePrototype, getUTCDay, 0, date_getUTCDay, ReadOrThrow)
METHOD(DatePrototype, getUTCFullYear, 0, date_getUTCFullYear, ReadOrThrow)
METHOD(DatePrototype, setUTCFullYear, 3, date_setUTCFullYear, ReadWriteOrCall)
METHOD(DatePrototype, getUTCHours, 0, date_getUTCHours, ReadOrThrow)
METHOD(DatePrototype, setUTCHours, 4, date_setUTCHours, ReadWriteOrCall)
METHOD(DatePrototype, getUTCMilliseconds, 0, date_getUTCMilliseconds, ReadOrThrow)
METHOD(DatePrototype, setUTCMilliseconds, 1, date_setUTCMilliseconds, ReadWriteOrCall)
METHOD(DatePrototype, getUTCMinutes, 0, date_getUTCMinutes, ReadOrThrow)
METHOD(DatePrototype, setUTCMinutes, 3, date_setUTCMinutes, ReadWriteOrCall)
METHOD(DatePrototype, getUTCMonth, 0, date_getUTCMonth, ReadOrThrow)
METHOD(DatePrototype, setUTCMonth, 2, date_setUTCMonth, ReadWriteOrCall)
METHOD(DatePrototype, getUTCSeconds, 0, date_getUTCSeconds, ReadOrThrow)
METHOD(DatePrototype, setUTCSeconds, 2, date_setUTCSeconds, ReadWriteOrCall)
METHOD(DatePrototype, valueOf, 0, date_getTime, ReadOrThrow)
METHOD(DatePrototype, getYear, 0, date_getYear, ReadOrThrow)
METHOD(DatePrototype, setYear, 1, date_setYear, ReadWriteOrCall)
METHOD(DatePrototype, toJSON, 1, date_toJSON, ReadOrCall)
METHOD(DatePrototype, toLocaleString, 0, date_toLocaleString, ReadOrCall)
METHOD(DatePrototype, toLocaleDateString, 0, date_toLocaleDateString, ReadOrCall)
METHOD(DatePrototype, toLocaleTimeString, 0, date_toLocaleTimeString, ReadOrCall)
SYMBOL_METHOD(DatePrototype, toPrimitive, 1, date_toPrimitive, ReadOrCall, CONFIGURABLE)

CONSTRUCTOR(DisposableStack, 0, disposable_stack_call, disposable_stack_construct, ReadWriteOrCall)
METHOD(DisposableStackPrototype, use, 1, disposable_stack_use, ReadWriteOrCall)
METHOD(DisposableStackPrototype, dispose, 0, disposable_stack_dispose, ReadWriteOrCall)
METHOD(DisposableStackPrototype, adopt, 2, disposable_stack_adopt, ReadWriteOrCall)
METHOD(DisposableStackPrototype, defer, 1, disposable_stack_defer, ReadWriteOrCall)
METHOD(DisposableStackPrototype, move, 0, disposable_stack_move, ReadWriteOrCall)
GETTER(DisposableStackPrototype, disposed, disposable_stack_disposed, ReadOrThrow)
SYMBOL_ALIAS(DisposableStackPrototype, dispose, dispose)
INTRINSIC_TAG(DisposableStackPrototype, "DisposableStack")

NAMESPACE(Reflect)
GLOBAL_METHOD(Reflect, defineProperty, 3, reflect_defineProperty, ReadWriteOrCall)
GLOBAL_METHOD(Reflect, deleteProperty, 2, reflect_deleteProperty, ReadWriteOrCall)
GLOBAL_METHOD(Reflect, apply, 3, reflect_apply, UnknownCall)
GLOBAL_METHOD(Reflect, construct, 2, reflect_construct, UnknownCall)
GLOBAL_METHOD(Reflect, get, 2, reflect_get, ReadOrCall)
GLOBAL_METHOD(Reflect, getOwnPropertyDescriptor, 2, reflect_getOwnPropertyDescriptor, ReadOrCall)
GLOBAL_METHOD(Reflect, getPrototypeOf, 1, reflect_getPrototypeOf, ReadOrCall)
GLOBAL_METHOD(Reflect, has, 2, reflect_has, ReadOrCall)
GLOBAL_METHOD(Reflect, isExtensible, 1, reflect_isExtensible, ReadOrCall)
GLOBAL_METHOD(Reflect, ownKeys, 1, reflect_ownKeys, ReadOrCall)
GLOBAL_METHOD(Reflect, preventExtensions, 1, reflect_preventExtensions, ReadWriteOrCall)
GLOBAL_METHOD(Reflect, set, 3, reflect_set, ReadWriteOrCall)
GLOBAL_METHOD(Reflect, setPrototypeOf, 2, reflect_setPrototypeOf, ReadWriteOrCall)

// Append registered globals to preserve existing intrinsic IDs.
CONSTRUCTOR(Proxy, 2, proxy_constructor, proxy_constructor, ReadOrAllocate)
GLOBAL_METHOD(Proxy, revocable, 2, proxy_revocable, ReadOrAllocate)

INTERNAL(is_generator_function_constructor, is_generator_function_constructor)
INTERNAL(is_async_function_constructor, is_async_function_constructor)
INTERNAL(is_async_generator_function_constructor, is_async_generator_function_constructor)
INTERNAL(eval_original, eval_original)
INTERNAL(eval_assign_global, eval_assign_global)
INTERNAL(eval_check_global, eval_check_global)
INTERNAL(eval_define_global, eval_define_global)
INTERNAL(matches_dynamic_arguments, matches_dynamic_arguments)
INTERNAL(matches_dynamic_forwarder, matches_dynamic_forwarder)
INTERNAL(snapshot_apply_arguments, snapshot_apply_arguments)
INTERNAL(script_declare_lexical, script_declare_lexical)
INTERNAL(script_write_lexical, script_write_lexical)
INTERNAL(script_delete_global, script_delete_global)

WELL_KNOWN(asyncIterator)
WELL_KNOWN(hasInstance)
WELL_KNOWN(isConcatSpreadable)
WELL_KNOWN(iterator)
WELL_KNOWN(match)
WELL_KNOWN(matchAll)
WELL_KNOWN(replace)
WELL_KNOWN(search)
WELL_KNOWN(species)
WELL_KNOWN(split)
WELL_KNOWN(toPrimitive)
WELL_KNOWN(toStringTag)
WELL_KNOWN(unscopables)
WELL_KNOWN(dispose)
WELL_KNOWN(asyncDispose)
OPTIONAL_REALM_VALUE(Iterator, builtin_Iterator)

// Realm aliases and access to lazily allocated constructors.
REALM_VALUE(parseInt, get_property(builtin_Number, ascii("parseInt")), WRITABLE | CONFIGURABLE)
REALM_VALUE(parseFloat, get_property(builtin_Number, ascii("parseFloat")), WRITABLE | CONFIGURABLE)
REALM_VALUE(Array, tsllvm_rt_array_constructor(), WRITABLE | CONFIGURABLE)
REALM_VALUE(eval, init_eval(), WRITABLE | CONFIGURABLE)
REALM_VALUE(decodeURI, native(uri_decode_full, "decodeURI", 1), WRITABLE | CONFIGURABLE)
REALM_VALUE(decodeURIComponent, native(uri_decode_component, "decodeURIComponent", 1), WRITABLE | CONFIGURABLE)
REALM_VALUE(encodeURI, native(uri_encode_full, "encodeURI", 1), WRITABLE | CONFIGURABLE)
REALM_VALUE(encodeURIComponent, native(uri_encode_component, "encodeURIComponent", 1), WRITABLE | CONFIGURABLE)
REALM_VALUE(escape, native(annex_escape, "escape", 1), WRITABLE | CONFIGURABLE)
REALM_VALUE(unescape, native(annex_unescape, "unescape", 1), WRITABLE | CONFIGURABLE)

ERROR_CONSTRUCTOR(Error, ERROR)
ERROR_CONSTRUCTOR(TypeError, TYPE_ERROR)
ERROR_CONSTRUCTOR(RangeError, RANGE_ERROR)
ERROR_CONSTRUCTOR(ReferenceError, REFERENCE_ERROR)
ERROR_CONSTRUCTOR(SyntaxError, SYNTAX_ERROR)
ERROR_CONSTRUCTOR(EvalError, EVAL_ERROR)
ERROR_CONSTRUCTOR(URIError, URI_ERROR)
ERROR_CONSTRUCTOR(SuppressedError, SUPPRESSED_ERROR)

#ifndef TSLLVM_CONSOLE_COMPILER
ERROR_STATIC_METHOD(captureStackTrace, make_error_capture_stack_trace)
#endif
ERROR_STATIC_METHOD(prepareStackTrace, make_error_prepare_stack_trace)
ERROR_STATIC_METHOD(isError, make_error_is_error)

GLOBAL_METHOD(String, fromCharCode, 1, string_from_char_code, CoerceOrAllocate)
GLOBAL_METHOD(String, fromCodePoint, 1, string_from_code_point, CoerceOrAllocate)
GLOBAL_METHOD(String, raw, 1, string_raw, ReadOrCall)
INTERNAL(template_object, template_object)
INTERNAL(eval_resolve_global, eval_resolve_global)

NAMESPACE(Atomics)
GLOBAL_METHOD(Atomics, load, 2, atomics_load, ReadOrCall)
GLOBAL_METHOD(Atomics, store, 3, atomics_store, ReadWriteOrCall)
GLOBAL_METHOD(Atomics, add, 3, atomics_add, ReadWriteOrCall)
GLOBAL_METHOD(Atomics, sub, 3, atomics_sub, ReadWriteOrCall)
GLOBAL_METHOD(Atomics, and, 3, atomics_and, ReadWriteOrCall)
GLOBAL_METHOD(Atomics, or, 3, atomics_or, ReadWriteOrCall)
GLOBAL_METHOD(Atomics, xor, 3, atomics_xor, ReadWriteOrCall)
GLOBAL_METHOD(Atomics, exchange, 3, atomics_exchange, ReadWriteOrCall)
GLOBAL_METHOD(Atomics, compareExchange, 4, atomics_compare_exchange, ReadWriteOrCall)
GLOBAL_METHOD(Atomics, isLockFree, 1, atomics_is_lock_free, ReadOrCall)
GLOBAL_METHOD(Atomics, wait, 4, atomics_wait, UnknownCall)
GLOBAL_METHOD(Atomics, waitAsync, 4, atomics_wait_async, UnknownCall)
GLOBAL_METHOD(Atomics, notify, 3, atomics_notify, UnknownCall)
GLOBAL_METHOD(Atomics, pause, 0, atomics_pause, UnknownCall)

#else // ITERATOR_HELPERS
ITERATOR_CONSTRUCTOR(Iterator, 0, iterator_class_call, iterator_class_construct, CoerceOrAllocate)
LAZY_METHOD(Iterator, from, 1, iterator_class_from, ReadOrCall)
LAZY_METHOD(Iterator, concat, 0, iterator_class_concat, ReadOrCall)
ACCESSOR(IteratorPrototype, constructor, iterator_get_constructor, iterator_set_constructor, ReadWriteOrThrow)
SYMBOL_ACCESSOR(IteratorPrototype, toStringTag, iterator_get_tag, iterator_set_tag, ReadWriteOrThrow)
LAZY_METHOD(IteratorPrototype, reduce, 1, iterator_reduce, ReadWriteOrCall)
LAZY_METHOD(IteratorPrototype, toArray, 0, iterator_to_array, ReadWriteOrCall)
LAZY_METHOD(IteratorPrototype, forEach, 1, iterator_for_each, ReadWriteOrCall)
LAZY_METHOD(IteratorPrototype, some, 1, iterator_some, ReadWriteOrCall)
LAZY_METHOD(IteratorPrototype, every, 1, iterator_every, ReadWriteOrCall)
LAZY_METHOD(IteratorPrototype, find, 1, iterator_find, ReadWriteOrCall)
LAZY_METHOD(IteratorPrototype, map, 1, iterator_map, ReadWriteOrCall)
LAZY_METHOD(IteratorPrototype, filter, 1, iterator_filter, ReadWriteOrCall)
LAZY_METHOD(IteratorPrototype, take, 1, iterator_take, ReadWriteOrCall)
LAZY_METHOD(IteratorPrototype, drop, 1, iterator_drop, ReadWriteOrCall)
LAZY_METHOD(IteratorPrototype, flatMap, 1, iterator_flat_map, ReadWriteOrCall)
LAZY_METHOD(WrappedIteratorPrototype, next, 0, wrapped_iterator_next, ReadWriteOrCall)
LAZY_METHOD(WrappedIteratorPrototype, return, 0, wrapped_iterator_return, ReadWriteOrCall)
LAZY_METHOD(IteratorHelperPrototype, next, 0, iterator_helper_next, ReadWriteOrCall)
LAZY_METHOD(IteratorHelperPrototype, return, 0, iterator_helper_return, ReadWriteOrCall)
INTRINSIC_TAG(IteratorHelperPrototype, "Iterator Helper")
SYMBOL_METHOD(IteratorPrototype, dispose, 0, iterator_dispose, ReadWriteOrCall, WRITABLE | CONFIGURABLE)

#endif // ITERATOR_HELPERS
#else
// ARRAY_METHOD(owner, name, arity, native entry, effects)
ARRAY_METHOD(Prototype, push, 1, array_push, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, pop, 0, array_pop, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, shift, 0, array_shift, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, unshift, 1, array_unshift, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, slice, 2, array_slice, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, splice, 2, array_splice, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, concat, 1, array_concat, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, join, 1, array_join, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, toString, 0, array_tostring, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, indexOf, 1, array_index_of, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, lastIndexOf, 1, array_last_index_of, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, includes, 1, array_includes, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, reverse, 0, array_reverse, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, fill, 1, array_fill, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, at, 1, array_at, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, forEach, 1, array_for_each, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, map, 1, array_map, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, filter, 1, array_filter, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, reduce, 1, array_reduce, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, reduceRight, 1, array_reduce_right, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, some, 1, array_some, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, every, 1, array_every, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, find, 1, array_find, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, findIndex, 1, array_find_index, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, findLast, 1, array_find_last, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, findLastIndex, 1, array_find_last_index, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, sort, 1, array_sort, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, flat, 0, array_flat, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, flatMap, 1, array_flat_map, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, keys, 0, array_keys, ReadOrAllocate)
ARRAY_METHOD(Prototype, values, 0, array_values, ReadOrAllocate)
ARRAY_METHOD(Prototype, entries, 0, array_entries, ReadOrAllocate)
ARRAY_METHOD(Static, isArray, 1, array_is_array, ReadOrCall)
ARRAY_METHOD(Static, of, 0, array_of, ReadOrWriteOrCall)
ARRAY_METHOD(Static, from, 1, array_from, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, toReversed, 0, array_to_reversed, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, toSorted, 1, array_to_sorted, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, toSpliced, 2, array_to_spliced, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, with, 2, array_with, ReadOrWriteOrCall)
ARRAY_METHOD(Prototype, copyWithin, 2, array_copy_within, ReadOrWriteOrCall)
#ifndef TSLLVM_CONSOLE_COMPILER
ARRAY_METHOD(Prototype, toLocaleString, 0, array_to_locale_string, ReadOrWriteOrCall)
ARRAY_METHOD(Static, fromAsync, 1, array_from_async, ReadOrWriteOrCall)
#endif
#endif

ARRAY_PROTOTYPE_ALIAS(iterator, values, array_iterable)
ARRAY_STATIC_GETTER(species, iterator_identity)
#undef METHOD
#undef BUILTIN_MODULE
#undef BUILTIN_MODULE_PATH
#undef BUILTIN_EXPORTS
#undef BUILTIN_METHOD
#undef NODE_EVENT_METHOD
#undef NODE_EVENT_ALIAS
#undef NODE_URL_PARAM_METHOD
// The plain precompiled runtime omits Temporal; its Temporal variant has it.
#if !defined(TSLLVM_PRECOMPILED_RUNTIME) || defined(TSLLVM_WITH_TEMPORAL)
OPTIONAL_REALM_VALUE(Temporal, TEMPORAL_REALM_VALUE)
#endif

#undef OPTIONAL_REALM_VALUE
#undef REALM_ACCESSOR
#undef NODE_BUFFER_NUMBER
#undef NODE_BUFFER_ALIAS
#undef NODE_BUFFER_METHOD
#undef NODE_BUFFER_FACTORY
#undef ASYNC_CONSTRUCTOR
#undef ASYNC_FUNCTION
#undef TIMER_FUNCTION
#undef ASYNC_VALUE
#undef PROMISE_METHOD
#undef PROMISE_SYMBOL_GETTER
#undef ASYNC_DISPOSABLE_METHOD
#undef HOST_METHOD
#undef HOST_ALIAS
#undef HOST_SYMBOL_METHOD
#undef HOST_EXPORT
#undef HOST_ACCESSOR
#undef CONSOLE
#undef REALM_VALUE
#undef REALM_CONSTANT
#undef CONSTRUCTOR
#undef NAMESPACE
#undef MATH_METHOD
#undef MATH_CONSTANT
#undef NUMBER_GLOBAL
#undef GLOBAL_METHOD
#undef INTERNAL
#undef SYMBOL_GETTER
#undef GETTER
#undef INTRINSIC_TAG
#undef SYMBOL_ALIAS
#undef ALIAS
#undef SYMBOL_METHOD
#undef NUMBER_CONSTANT
#undef OPTIONAL_METHOD
#undef NATIVE_ITERATOR_PROTOTYPE
#undef WELL_KNOWN
#undef ERROR_CONSTRUCTOR
#undef ERROR_STATIC_METHOD
#undef ITERATOR_CONSTRUCTOR
#undef LAZY_METHOD
#undef ACCESSOR
#undef SYMBOL_ACCESSOR
#undef ARRAY_METHOD
#undef ARRAY_PROTOTYPE_ALIAS
#undef ARRAY_STATIC_GETTER
#undef TSLLVM_ARRAY_METHODS
}]>;

def C_tsllvm_realm_bindings : CDefinitionFile<"runtime/abi/tsllvm_realm_bindings.def", [{// Globals installed by the synchronous realm. ASYNC_* bindings are installed
// by the dispatcher and stay conservative at this boundary.
#ifndef REALM_BINDING
#define REALM_BINDING(...)
#endif
#ifndef REALM_NATIVE_DISPATCH
#define REALM_NATIVE_DISPATCH(...)
#endif
#ifndef REALM_FAMILY
#define REALM_FAMILY(...)
#endif
REALM_BINDING(console)
REALM_BINDING(Math)
#define NAMESPACE(name) REALM_BINDING(name)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects) \
  REALM_BINDING(name)
#define NUMBER_GLOBAL(name, entry) REALM_BINDING(name)
#define REALM_VALUE(name, entry, flags) REALM_BINDING(name)
#define REALM_ACCESSOR(name, ...) REALM_BINDING(name)
#define OPTIONAL_REALM_VALUE(name, entry) REALM_BINDING(name)
#define REALM_CONSTANT(name, entry) REALM_BINDING(name)
#define ERROR_CONSTRUCTOR(name, kind) REALM_BINDING(name)
#include "tsllvm_intrinsics.def"

REALM_NATIVE_DISPATCH(Atomics, waitAsync)

// These families only obtain their first JS instance through a realm
// constructor or its static native entry. Once rooted, keep all of the
// family's constructors, prototypes, and initialization dependencies.
REALM_FAMILY(Proxy, PROXY)
REALM_FAMILY(Date, DATE)
REALM_FAMILY(DisposableStack, DISPOSAL)
REALM_FAMILY(Map, COLLECTIONS)
REALM_FAMILY(Set, COLLECTIONS)
REALM_FAMILY(WeakMap, COLLECTIONS)
REALM_FAMILY(WeakSet, COLLECTIONS)
REALM_FAMILY(WeakRef, COLLECTIONS)
REALM_FAMILY(FinalizationRegistry, COLLECTIONS)
REALM_FAMILY(ArrayBuffer, BINARY)
REALM_FAMILY(SharedArrayBuffer, BINARY)
REALM_FAMILY(DataView, BINARY)
#define TYPED_ARRAY_INTRINSIC(name, kind, shift) REALM_FAMILY(name, BINARY)
#include "tsllvm_typed_array_intrinsics.def"
#undef REALM_BINDING
#undef REALM_NATIVE_DISPATCH
#undef REALM_FAMILY
}]>;

def C_tsllvm_regexp_helpers : CDefinitionFile<"runtime/abi/tsllvm_regexp_helpers.def", [{// The native emitter's instruction and exit codes in ABI order. A step or the
// character-set test calls the private matcher helper at its own index; the
// character-set helper has its own operand types in dyn. The tsllvm-regexp
// build generates the Rust mirror from these rows.
#ifndef REGEXP_STEP
#define REGEXP_STEP(name)
#endif
#ifndef REGEXP_CHARACTER
#define REGEXP_CHARACTER(name)
#endif
#ifndef REGEXP_OP
#define REGEXP_OP(name)
#endif
#ifndef REGEXP_EXIT
#define REGEXP_EXIT(name)
#endif
REGEXP_STEP(get)
REGEXP_STEP(set)
REGEXP_STEP(clear)
REGEXP_STEP(depth)
REGEXP_STEP(truncate)
REGEXP_STEP(push)
REGEXP_STEP(pop)
REGEXP_STEP(visit)
REGEXP_STEP(read)
REGEXP_STEP(assert)
REGEXP_STEP(reference)
REGEXP_CHARACTER(character)
REGEXP_OP(NOT_EQUAL)
REGEXP_OP(LESS)
REGEXP_OP(AT_LEAST)
REGEXP_OP(OR)
REGEXP_OP(ADD)
// Block exits are numbered separately.
REGEXP_EXIT(RETURN)
REGEXP_EXIT(JUMP)
REGEXP_EXIT(BRANCH)
REGEXP_EXIT(SWITCH)
#undef REGEXP_STEP
#undef REGEXP_CHARACTER
#undef REGEXP_OP
#undef REGEXP_EXIT
}]>;

def C_tsllvm_string_html : CDefinitionFile<"runtime/abi/tsllvm_string_html.def", [{#ifndef STRING_HTML
#define STRING_HTML(...)
#endif
STRING_HTML(anchor, 1, "a", "name")
STRING_HTML(big, 0, "big", "")
STRING_HTML(blink, 0, "blink", "")
STRING_HTML(bold, 0, "b", "")
STRING_HTML(fixed, 0, "tt", "")
STRING_HTML(fontcolor, 1, "font", "color")
STRING_HTML(fontsize, 1, "font", "size")
STRING_HTML(italics, 0, "i", "")
STRING_HTML(link, 1, "a", "href")
STRING_HTML(small, 0, "small", "")
STRING_HTML(strike, 0, "strike", "")
STRING_HTML(sub, 0, "sub", "")
STRING_HTML(sup, 0, "sup", "")
#undef STRING_HTML
}]>;

def C_tsllvm_typed_array_intrinsics : CDefinitionFile<"runtime/abi/tsllvm_typed_array_intrinsics.def", [{// TYPED_ARRAY_INTRINSIC(name, element kind, log2(bytes per element))
#ifndef TYPED_ARRAY_INTRINSIC
#define TYPED_ARRAY_INTRINSIC(...)
#endif
TYPED_ARRAY_INTRINSIC(Int8Array, BIN_INT8, 0)
TYPED_ARRAY_INTRINSIC(Uint8Array, BIN_UINT8, 0)
TYPED_ARRAY_INTRINSIC(Uint8ClampedArray, BIN_UINT8_CLAMPED, 0)
TYPED_ARRAY_INTRINSIC(Int16Array, BIN_INT16, 1)
TYPED_ARRAY_INTRINSIC(Uint16Array, BIN_UINT16, 1)
TYPED_ARRAY_INTRINSIC(Int32Array, BIN_INT32, 2)
TYPED_ARRAY_INTRINSIC(Uint32Array, BIN_UINT32, 2)
TYPED_ARRAY_INTRINSIC(Float16Array, BIN_FLOAT16, 1)
TYPED_ARRAY_INTRINSIC(Float32Array, BIN_FLOAT32, 2)
TYPED_ARRAY_INTRINSIC(Float64Array, BIN_FLOAT64, 3)
TYPED_ARRAY_INTRINSIC(BigInt64Array, BIN_BIGINT64, 3)
TYPED_ARRAY_INTRINSIC(BigUint64Array, BIN_BIGUINT64, 3)
#undef TYPED_ARRAY_INTRINSIC
}]>;

def C_BackendAbi : CDefinitionFile<"crates/tsllvm-backend/cpp/BackendAbi.def", [{// The C ABI between tsllvm_compile and src/lib.rs. BackendOptions.h and
// IntlReachability.inc expand these rows in C++; build.rs preprocesses them
// into the Rust mirror. Unused macros default to empty.
#ifndef COMPILE_OPTION
#define COMPILE_OPTION(type, field)
#endif
#ifndef COMPILE_FLAG
#define COMPILE_FLAG(name, bit)
#endif
#ifndef LINK_REQUIREMENT
#define LINK_REQUIREMENT(name, bit)
#endif
#ifndef ICU_ENTRY
#define ICU_ENTRY(symbol, requirement)
#endif
#ifndef PHASE_TIMING
#define PHASE_TIMING(name)
#endif

// TsllvmCompileOptionsV1 fields in ABI order. A null output path skips that
// artifact. Types: u32, usize, str (nullable C string), strs (C string array).
COMPILE_OPTION(u32, version)
COMPILE_OPTION(u32, flags)
COMPILE_OPTION(u32, optLevel)
COMPILE_OPTION(str, pipeline)
COMPILE_OPTION(str, target)
COMPILE_OPTION(str, cpu)
COMPILE_OPTION(str, features)
COMPILE_OPTION(str, relocationModel)
COMPILE_OPTION(str, codeModel)
COMPILE_OPTION(strs, arguments)
COMPILE_OPTION(usize, argumentCount)
COMPILE_OPTION(str, loweredMLIR)
COMPILE_OPTION(str, llvmIR)
COMPILE_OPTION(str, bitcode)
COMPILE_OPTION(str, assembly)
COMPILE_OPTION(str, object)

// Bits of TsllvmCompileOptionsV1::flags.
COMPILE_FLAG(Verbose, 0)
COMPILE_FLAG(PrintPasses, 1)
COMPILE_FLAG(TimePasses, 2)
COMPILE_FLAG(Sections, 3)
COMPILE_FLAG(JscEncoding, 4)
COMPILE_FLAG(FlushNativeStdio, 5)
COMPILE_FLAG(KeepBuiltins, 6)
COMPILE_FLAG(SeparateRuntime, 7)
COMPILE_FLAG(DisableStableOwnData, 8)
COMPILE_FLAG(Library, 9)
COMPILE_FLAG(DebugLineTables, 10)
COMPILE_FLAG(DebugFull, 11)
COMPILE_FLAG(HotColdSplitting, 12)
COMPILE_FLAG(CheckLlvmFacts, 13)
COMPILE_FLAG(PrintSpecialization, 14)

// Bits of tsllvm_compile's *requirements, each a NativeRequirements field:
// native inputs the driver links only when the program reaches them.
LINK_REQUIREMENT(normalization, 0)
LINK_REQUIREMENT(intl_locale, 1)
LINK_REQUIREMENT(intl_number, 2)
LINK_REQUIREMENT(intl_collator, 3)
LINK_REQUIREMENT(intl_date, 4)
LINK_REQUIREMENT(intl_plural, 5)
LINK_REQUIREMENT(intl_relative, 6)
LINK_REQUIREMENT(intl_number_locale, 7)
LINK_REQUIREMENT(intl_segmenter, 8)
LINK_REQUIREMENT(intl_list, 9)
LINK_REQUIREMENT(intl_display, 10)
LINK_REQUIREMENT(intl_collator_locale, 11)
LINK_REQUIREMENT(intl_date_locale, 12)
LINK_REQUIREMENT(intl_list_locale, 13)
LINK_REQUIREMENT(intl_locale_week, 14)
LINK_REQUIREMENT(intl_relative_locale, 15)
LINK_REQUIREMENT(intl_plural_locale, 16)
LINK_REQUIREMENT(intl_segmenter_locale, 17)
LINK_REQUIREMENT(intl_display_locale, 18)
LINK_REQUIREMENT(intl_locale_values, 19)
LINK_REQUIREMENT(temporal_runtime, 29)
LINK_REQUIREMENT(precompiled_runtime, 30)
LINK_REQUIREMENT(regexp_compiler, 31)

// ICU provider entry points. A use that survives internalization and dead-code
// elimination selects the requirement's service data.
ICU_ENTRY(tsllvm_icu_locale_canonicalize, intl_locale)
ICU_ENTRY(tsllvm_icu_locale_property, intl_locale)
ICU_ENTRY(tsllvm_icu_locale_transform, intl_locale)
ICU_ENTRY(tsllvm_icu_locale_case, intl_locale)
ICU_ENTRY(tsllvm_icu_number_en_us, intl_number)
ICU_ENTRY(tsllvm_icu_number_with_skeleton_en_us, intl_number)
ICU_ENTRY(tsllvm_icu_number_parts_en_us, intl_number)
ICU_ENTRY(tsllvm_icu_collator_en_us, intl_collator)
ICU_ENTRY(tsllvm_icu_date_prime_default_zone, intl_date)
ICU_ENTRY(tsllvm_icu_resolve_date_zone, intl_date)
ICU_ENTRY(tsllvm_icu_date_en_us, intl_date)
ICU_ENTRY(tsllvm_icu_date_with_skeleton_en_us, intl_date)
ICU_ENTRY(tsllvm_icu_date_with_styles_en_us, intl_date)
ICU_ENTRY(tsllvm_icu_date_method_en_us, intl_date)
ICU_ENTRY(tsllvm_icu_plural_en_us, intl_plural)
ICU_ENTRY(tsllvm_icu_relative_en_us, intl_relative)
ICU_ENTRY(tsllvm_icu_relative_parts_en_us, intl_relative)
ICU_ENTRY(tsllvm_icu_resolve_number_locale, intl_number_locale)
ICU_ENTRY(tsllvm_icu_configure_number_locale, intl_number_locale)
ICU_ENTRY(tsllvm_icu_currency_digits, intl_number_locale)
ICU_ENTRY(tsllvm_icu_numbering_system, intl_number_locale)
ICU_ENTRY(tsllvm_icu_number_at_locale, intl_number_locale)
ICU_ENTRY(tsllvm_icu_number_parts_at_locale, intl_number_locale)
ICU_ENTRY(tsllvm_icu_number_range, intl_number_locale)
ICU_ENTRY(tsllvm_icu_number_supports_locale, intl_number_locale)
ICU_ENTRY(tsllvm_icu_segment_containing_en_us, intl_segmenter)
ICU_ENTRY(tsllvm_icu_list_en_us, intl_list)
ICU_ENTRY(tsllvm_icu_list_parts_en_us, intl_list)
ICU_ENTRY(tsllvm_icu_display_name_en_us, intl_display)
ICU_ENTRY(tsllvm_icu_resolve_collator_locale, intl_collator_locale)
ICU_ENTRY(tsllvm_icu_resolve_collator_options, intl_collator_locale)
ICU_ENTRY(tsllvm_icu_collator_at_locale, intl_collator_locale)
ICU_ENTRY(tsllvm_icu_collator_describe, intl_collator_locale)
ICU_ENTRY(tsllvm_icu_collator_supports_locale, intl_collator_locale)
ICU_ENTRY(tsllvm_icu_resolve_date_locale, intl_date_locale)
ICU_ENTRY(tsllvm_icu_configure_date_locale, intl_date_locale)
ICU_ENTRY(tsllvm_icu_date_with_options, intl_date_locale)
ICU_ENTRY(tsllvm_icu_date_parts, intl_date_locale)
ICU_ENTRY(tsllvm_icu_date_range, intl_date_locale)
ICU_ENTRY(tsllvm_icu_date_describe, intl_date_locale)
ICU_ENTRY(tsllvm_icu_date_at_locale, intl_date_locale)
ICU_ENTRY(tsllvm_icu_date_method_at_locale, intl_date_locale)
ICU_ENTRY(tsllvm_icu_date_supports_locale, intl_date_locale)
ICU_ENTRY(tsllvm_icu_resolve_list_locale, intl_list_locale)
ICU_ENTRY(tsllvm_icu_list_supports_locale, intl_list_locale)
ICU_ENTRY(tsllvm_icu_list_at_locale, intl_list_locale)
ICU_ENTRY(tsllvm_icu_list_parts_at_locale, intl_list_locale)
ICU_ENTRY(tsllvm_icu_locale_week, intl_locale_week)
ICU_ENTRY(tsllvm_icu_resolve_relative_locale, intl_relative_locale)
ICU_ENTRY(tsllvm_icu_relative_supports_locale, intl_relative_locale)
ICU_ENTRY(tsllvm_icu_relative_at_locale, intl_relative_locale)
ICU_ENTRY(tsllvm_icu_relative_parts_at_locale, intl_relative_locale)
ICU_ENTRY(tsllvm_icu_relative_numbering_system, intl_relative_locale)
ICU_ENTRY(tsllvm_icu_resolve_plural_locale, intl_plural_locale)
ICU_ENTRY(tsllvm_icu_plural_supports_locale, intl_plural_locale)
ICU_ENTRY(tsllvm_icu_plural_at_locale, intl_plural_locale)
ICU_ENTRY(tsllvm_icu_plural_range, intl_plural_locale)
ICU_ENTRY(tsllvm_icu_plural_categories, intl_plural_locale)
ICU_ENTRY(tsllvm_icu_resolve_segmenter_locale, intl_segmenter_locale)
ICU_ENTRY(tsllvm_icu_segment_containing, intl_segmenter_locale)
ICU_ENTRY(tsllvm_icu_segmenter_supports_locale, intl_segmenter_locale)
ICU_ENTRY(tsllvm_icu_segment_iterator_open, intl_segmenter_locale)
ICU_ENTRY(tsllvm_icu_segment_iterator_next, intl_segmenter_locale)
ICU_ENTRY(tsllvm_icu_segment_iterator_close, intl_segmenter_locale)
ICU_ENTRY(tsllvm_icu_resolve_display_locale, intl_display_locale)
ICU_ENTRY(tsllvm_icu_display_name, intl_display_locale)
ICU_ENTRY(tsllvm_icu_display_supports_locale, intl_display_locale)
ICU_ENTRY(tsllvm_icu_display_resolved_locale, intl_display_locale)
ICU_ENTRY(tsllvm_icu_locale_values, intl_locale_values)

// TsllvmPhaseTimings fields: elapsed nanoseconds per backend phase.
PHASE_TIMING(mlir_parse)
PHASE_TIMING(mlir_passes)
PHASE_TIMING(runtime_load)
PHASE_TIMING(llvm_translate)
PHASE_TIMING(runtime_link)
PHASE_TIMING(llvm_opt)
PHASE_TIMING(codegen)

#undef COMPILE_OPTION
#undef COMPILE_FLAG
#undef LINK_REQUIREMENT
#undef ICU_ENTRY
#undef PHASE_TIMING
}]>;
