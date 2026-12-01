// pyhost - run Python scripts in a C++ application, with the Python installed on the machine
// Copyright (C) 2026 Thomas Gourgnier
// SPDX-License-Identifier: MIT

#pragma once

#include <string>
#include "pyhost_date.h"
#include "pyhost_json.h"

namespace pyhost
{
	enum class Status
	{
		Ok,
		NotFound,		// no Python, or nothing usable in the given folder
		TooOld,			// older than Python 3.12
		Failed			// Python is there but could not be started
	};

	enum class Stream { Out, Error };

	// Derive from this class to publish methods to the scripts. One instance at a time, used from a single thread.
	class Host
	{
	public:
		Host() = default;
		virtual ~Host();
		Host(const Host&) = delete;
		Host& operator=(const Host&) = delete;

		// Finds and starts Python. Windows: python_folder (UTF-8) is optional, the folder which holds python3.dll.
		// Linux uses the library the program is linked to, and ignores it.
		Status initialize(const std::string& python_folder = "");
		void finalize();

		// Compiles a script without running it
		bool check(const std::string& path);
		// Runs a script
		bool run(const std::string& path);
		// Calls a function of the last script run; params is a dictionary of named parameters
		bool call(const std::string& function, const Value& params = Value::object(), Value* result = nullptr);

		// Message of the last error
		const std::string& error() const { return _error; }
		// Version of Python, empty before initialize
		const std::string& version() const { return _version; }

		// Date written by the default output, "%F %T" by default; "" removes it. False if a code is unknown
		bool set_date_format(const std::string& format) { return _date.set(format); }
		// The current local date and time in this format, for your own output
		std::string now() const { return _date.now(); }

		// Called when a script calls app.name(...): override it to publish your methods
		virtual Value method_called(const std::string& name, const Value& params);
		// Called for each line printed by Python (print, errors), while the script runs. The line has no date: the default
		// implementation adds it and writes to the console
		virtual void output(Stream stream, const std::string& line);

	private:
		bool _initialized = false;
		std::string _error;
		std::string _version;
		DateFormat _date;

		bool request(const char* function, const std::string& first, const std::string* second, Value* result);
	};
}
