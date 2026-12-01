// pyhost - run Python scripts in a C++ application, with the Python installed on the machine
// Copyright (C) 2026 Thomas Gourgnier
// SPDX-License-Identifier: MIT

#include "pyhost.h"

#ifdef _WIN32
#	ifndef WIN32_LEAN_AND_MEAN
#		define WIN32_LEAN_AND_MEAN
#	endif
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <windows.h>
#endif

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <vector>

// Stable ABI: one build works with any Python >= 3.12. _DEBUG is hidden from Python.h (it would ask for the debug libraries).
#ifdef _DEBUG
#	undef _DEBUG
#	define PYHOST_RESTORE_DEBUG
#endif
#define Py_LIMITED_API 0x030C0000
#define PY_SSIZE_T_CLEAN
#include <Python.h>
#ifdef PYHOST_RESTORE_DEBUG
#	define _DEBUG
#endif

// Windows: python3.dll is loaded on demand (/DELAYLOAD), so only functions can be used, never the data of the DLL.
// So no Py_None, Py_RETURN_NONE or PyExc_xxx here (Py_BuildValue("") gives None).

namespace fs = std::filesystem;

namespace pyhost
{
	static Host* g_host = nullptr;
	static PyObject* g_module = nullptr;		// the Python part of the library

	//-------------------------------------------------------------------------
	// The Python part: it does the JSON, the redirection of the output and the "app" module of the scripts
	//-------------------------------------------------------------------------

	static const char* BOOTSTRAP = R"PY(
import json, os, sys, tokenize, traceback, types
import _pyhost

class _Output:
    encoding = "utf-8"
    errors = "replace"

    def __init__(self, stream):
        self.stream = stream
        self.pending = ""

    def write(self, text):
        self.pending += text
        while "\n" in self.pending:
            line, self.pending = self.pending.split("\n", 1)
            _pyhost.write(self.stream, line.encode("utf-8", "replace"))
        return len(text)

    def flush(self):
        if self.pending:
            line, self.pending = self.pending, ""
            _pyhost.write(self.stream, line.encode("utf-8", "replace"))

    def isatty(self):
        return False

sys.stdout = _Output(0)
sys.stderr = _Output(1)

def _method(name):
    if name.startswith("__"):
        raise AttributeError(name)
    def method(**params):
        reply = json.loads(_pyhost.call(name, json.dumps(params)))
        if "error" in reply:
            raise RuntimeError(reply["error"])
        return reply["result"]
    return method

app = types.ModuleType("app")
app.__getattr__ = _method
sys.modules["app"] = app

_script = {}

def _answer(action):
    try:
        return json.dumps({"result": action()})
    except SyntaxError as e:
        message = f"{e.filename}({e.lineno},{e.offset}): {e.msg}"
        print(message, file=sys.stderr)
        return json.dumps({"error": message})
    except BaseException as e:
        sys.stdout.flush()
        # the first frames are those of pyhost: they are not shown
        trace = e.__traceback__
        while trace and trace.tb_frame.f_code.co_filename == "<pyhost>":
            trace = trace.tb_next
        traceback.print_exception(type(e), e, trace)
        return json.dumps({"error": f"{type(e).__name__}: {e}"})
    finally:
        sys.stdout.flush()
        sys.stderr.flush()

def _compile(path):
    with tokenize.open(path) as f:
        return compile(f.read(), path, "exec")

def check(path):
    def action():
        _compile(path)
    return _answer(action)

def run(path):
    def action():
        global _script
        _script = {}
        code = _compile(path)
        folder = os.path.dirname(os.path.abspath(path))
        if folder not in sys.path:
            sys.path.insert(0, folder)
        _script = {"__name__": "__main__", "__file__": path}
        exec(code, _script)
    return _answer(action)

def call(name, params):
    def action():
        function = _script.get(name)
        if not callable(function):
            raise NameError(f"the script has no function '{name}'")
        return function(**json.loads(params))
    return _answer(action)
)PY";

	//-------------------------------------------------------------------------
	// The native module _pyhost: the two functions Python uses to call the application
	//-------------------------------------------------------------------------

	static PyObject* native_write(PyObject*, PyObject* args)
	{
		int stream = 0;
		const char* line = nullptr;
		Py_ssize_t size = 0;
		if (!PyArg_ParseTuple(args, "iy#", &stream, &line, &size))
			return nullptr;
		if (g_host)
		{
			// a C++ exception must not cross Python
			try
			{
				g_host->output(stream ? Stream::Error : Stream::Out, std::string(line, (size_t)size));
			}
			catch (...)
			{
			}
		}
		return Py_BuildValue("");
	}

	static PyObject* native_call(PyObject*, PyObject* args)
	{
		const char* name = nullptr;
		const char* params = nullptr;
		if (!PyArg_ParseTuple(args, "ss", &name, &params))
			return nullptr;
		Value reply = Value::object();
		try
		{
			if (!g_host)
				throw Error("no application");
			reply.set("result", g_host->method_called(name, Value::parse(params)));
		}
		catch (const std::exception& e)
		{
			reply.set("error", std::string(name) + ": " + e.what());
		}
		catch (...)
		{
			reply.set("error", std::string(name) + ": unknown C++ exception");
		}
		const std::string text = reply.dump();
		return PyUnicode_FromStringAndSize(text.data(), (Py_ssize_t)text.size());
	}

	static PyMethodDef g_methods[] = {
		{ "write", native_write, METH_VARARGS, nullptr },
		{ "call", native_call, METH_VARARGS, nullptr },
		{ nullptr, nullptr, 0, nullptr }
	};
	static PyModuleDef g_definition = { PyModuleDef_HEAD_INIT, "_pyhost", nullptr, -1, g_methods };

	static PyObject* create_native_module()
	{
		return PyModule_Create(&g_definition);
	}

	//-------------------------------------------------------------------------
	// Search of Python
	//-------------------------------------------------------------------------

	// True from Python 3.12; version receives the number alone
	static bool recent_enough(const char* text, std::string& version)
	{
		int major = 0, minor = 0;
#ifdef _WIN32
		const int count = sscanf_s(text, "%d.%d", &major, &minor);
#else
		const int count = std::sscanf(text, "%d.%d", &major, &minor);
#endif
		if (count != 2 || major != 3 || minor < 12)
			return false;
		version = text;
		version = version.substr(0, version.find(' '));
		return true;
	}

#ifdef _WIN32
	// The folders registered by the Python installers (user first, then machine), the most recent version first
	static std::vector<fs::path> registered_folders()
	{
		std::vector<std::pair<int, fs::path>> found;
		for (HKEY root : { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE })
		{
			HKEY core = nullptr;
			if (RegOpenKeyExW(root, L"SOFTWARE\\Python\\PythonCore", 0, KEY_READ, &core) != ERROR_SUCCESS)
				continue;
			wchar_t tag[64];
			for (DWORD i = 0;; i++)
			{
				DWORD length = 64;
				if (RegEnumKeyExW(core, i, tag, &length, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
					break;
				int major = 0, minor = 0;
				if (swscanf_s(tag, L"%d.%d", &major, &minor) != 2 || major != 3)
					continue;
				const std::wstring key = std::wstring(tag) + L"\\InstallPath";
				wchar_t folder[MAX_PATH] = {};
				DWORD size = sizeof(folder);
				if (RegGetValueW(core, key.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, folder, &size) == ERROR_SUCCESS)
					found.push_back({ minor, fs::path(folder) });
			}
			RegCloseKey(core);
		}
		std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
		std::vector<fs::path> folders;
		for (const auto& f : found)
			folders.push_back(f.second);
		wchar_t file[MAX_PATH] = {};
		if (SearchPathW(nullptr, L"python3.dll", nullptr, MAX_PATH, file, nullptr))
			folders.push_back(fs::path(file).parent_path());
		return folders;
	}

	// Loads python3.dll from a folder. The version is read with GetProcAddress: a DLL which is too old can still be released.
	static Status load(const fs::path& folder, std::string& version)
	{
		std::error_code ec;
		const fs::path dll = fs::absolute(folder / L"python3.dll", ec);
		if (ec || !fs::exists(dll, ec))
			return Status::NotFound;
		HMODULE module = LoadLibraryExW(dll.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
		if (!module)
			return Status::NotFound;		// for example a 32 bit Python for a 64 bit application
		using GetVersion = const char* (*)();
		const auto get_version = reinterpret_cast<GetVersion>(GetProcAddress(module, "Py_GetVersion"));
		if (!recent_enough(get_version ? get_version() : "", version))
		{
			FreeLibrary(module);
			return Status::TooOld;
		}
		return Status::Ok;
	}

	static Status find_python(const std::string& python_folder, std::string& version)
	{
		std::vector<fs::path> folders;
		if (python_folder.empty())
			folders = registered_folders();
		else
			folders.push_back(fs::u8path(python_folder));

		Status status = Status::NotFound;
		for (const fs::path& folder : folders)
		{
			const Status s = load(folder, version);
			if (s == Status::Ok)
			{
				_wputenv_s(L"PYTHONHOME", folder.c_str());
				_wputenv_s(L"PYTHONUTF8", L"1");
				return s;
			}
			if (s == Status::TooOld)
				status = s;
		}
		return status;
	}
#else
	// Linux: the library of Python is the one the program is linked to (see linux/link-python.sh)
	static Status find_python(const std::string&, std::string& version)
	{
		setenv("PYTHONUTF8", "1", 1);
		return recent_enough(Py_GetVersion(), version) ? Status::Ok : Status::TooOld;
	}
#endif

	//-------------------------------------------------------------------------
	// Host
	//-------------------------------------------------------------------------

	Host::~Host()
	{
		finalize();
	}

	Status Host::initialize(const std::string& python_folder)
	{
		if (_initialized)
			return Status::Ok;
		if (g_host)
		{
			_error = "another host is already running";
			return Status::Failed;
		}

		const Status status = find_python(python_folder, _version);
		if (status != Status::Ok)
		{
			_error = status == Status::TooOld ? "Python 3.12 or later is required" : "Python was not found";
			return status;
		}

		static bool registered = false;		// the list of the built-in modules survives Py_Finalize
		if (!registered)
		{
			if (PyImport_AppendInittab("_pyhost", create_native_module) != 0)
			{
				_error = "the native module could not be registered";
				return Status::Failed;
			}
			registered = true;
		}

		Py_InitializeEx(0);		// the signals stay those of the application
		if (!Py_IsInitialized())
		{
			_error = "Python failed to initialize";
			return Status::Failed;
		}
		g_host = this;

		PyObject* code = Py_CompileString(BOOTSTRAP, "<pyhost>", Py_file_input);
		g_module = code ? PyImport_ExecCodeModule("pyhost_bootstrap", code) : nullptr;
		Py_XDECREF(code);
		if (!g_module)
		{
			PyErr_Print();
			_error = "the Python part of pyhost could not be loaded";
			Py_Finalize();
			g_host = nullptr;
			return Status::Failed;
		}
		_initialized = true;
		_error.clear();
		return Status::Ok;
	}

	void Host::finalize()
	{
		if (!_initialized)
			return;
		Py_CLEAR(g_module);
		Py_Finalize();
		_initialized = false;
		g_host = nullptr;
	}

	// Calls a function of the Python part: it takes one or two texts and answers {"result": ...} or {"error": ...}
	bool Host::request(const char* function, const std::string& first, const std::string* second, Value* result)
	{
		if (!_initialized)
		{
			_error = "Python is not initialized";
			return false;
		}
		PyObject* answer = second
			? PyObject_CallMethod(g_module, function, "ss", first.c_str(), second->c_str())
			: PyObject_CallMethod(g_module, function, "s", first.c_str());
		Py_ssize_t size = 0;
		const char* text = answer ? PyUnicode_AsUTF8AndSize(answer, &size) : nullptr;
		if (!text)
		{
			PyErr_Print();
			Py_XDECREF(answer);
			_error = "the call to Python failed";
			return false;
		}
		bool ok = false;
		try
		{
			const Value reply = Value::parse(std::string(text, (size_t)size));
			ok = !reply.has("error");
			_error = ok ? "" : reply.get_string("error");
			if (ok && result)
				*result = reply.get("result");
		}
		catch (const Error& e)
		{
			_error = e.what();
		}
		Py_DECREF(answer);
		return ok;
	}

	bool Host::check(const std::string& path)
	{
		return request("check", path, nullptr, nullptr);
	}

	bool Host::run(const std::string& path)
	{
		return request("run", path, nullptr, nullptr);
	}

	bool Host::call(const std::string& function, const Value& params, Value* result)
	{
		const std::string text = params.dump();
		return request("call", function, &text, result);
	}

	Value Host::method_called(const std::string&, const Value&)
	{
		throw Error("unknown method");
	}

	void Host::output(Stream stream, const std::string& line)
	{
		std::fprintf(stream == Stream::Error ? stderr : stdout, "%s\n", _date.prefix(line).c_str());
	}
}
