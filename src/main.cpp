// Example: a script uses the methods of the application, and the application calls a function of the script
// Copyright (C) 2026 Thomas Gourgnier
// SPDX-License-Identifier: MIT
//
// usage: example [script.py] [python folder]

#include <filesystem>
#include <string>
#include "logger.h"
#include "pyhost.h"

class MyApplication : public pyhost::Host
{
	int _compute_limit = 10;

	void set_compute_limit(int limit) { _compute_limit = limit; }

	// the methods published to Python: app.name(parameter=value)
	pyhost::Value method_called(const std::string& name, const pyhost::Value& params) override
	{
		if (name == "set_compute_limit")
		{
			set_compute_limit(params.get_int("limit"));
			return {};
		}
		if (name == "get_compute_limit")
			return _compute_limit;
		return Host::method_called(name, params);
	}

	// what Python prints goes to the logger
	void output(pyhost::Stream stream, const std::string& line) override
	{
		if (stream == pyhost::Stream::Error)
			Logger::error(line);
		else
			Logger::log(line);
	}
};

// returns 0 when all went well
static int example(const std::string& script, const std::string& python_folder)
{
	MyApplication app;
	if (app.initialize(python_folder) != pyhost::Status::Ok)
	{
		Logger::error(app.error());
		return 1;
	}
	Logger::log("Python " + app.version());

	if (!app.check(script) || !app.run(script))
		return 2;

	// C++ calls a Python function with parameters: primes(limit=50, reverse=True)
	const pyhost::Value params = pyhost::Value::object().set("limit", 50).set("reverse", true);
	pyhost::Value result;
	if (!app.call("primes", params, &result))
		return 3;
	// the list returned by Python
	for (const pyhost::Value& prime : result.items())
		Logger::log("prime: " + std::to_string(prime.as_int()));
	return 0;
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
{
	namespace fs = std::filesystem;
	const fs::path script = argc > 1 ? fs::path(argv[1]) : fs::path(argv[0]).parent_path() / "scripts" / "demo.py";
	const std::string python_folder = argc > 2 ? fs::path(argv[2]).u8string() : "";

	Logger::set_output(LogOutput::Console | LogOutput::File);
	Logger::start();
	const int code = example(script.u8string(), python_folder);
	Logger::stop();
	return code;
}
