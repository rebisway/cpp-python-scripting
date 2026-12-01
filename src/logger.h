// A small logger writing from a dedicated thread. Optional: pyhost does not depend on it. Uses pyhost_date.h.
// Copyright (C) 2026 Thomas Gourgnier
// SPDX-License-Identifier: MIT

#pragma once

#include <functional>
#include <string>

// Destinations, they can be combined: LogOutput::File | LogOutput::Console
enum class LogOutput { None = 0, File = 1, Console = 2, Callback = 4 };

inline LogOutput operator|(LogOutput a, LogOutput b)
{
	return static_cast<LogOutput>(static_cast<int>(a) | static_cast<int>(b));
}

class Logger
{
public:
	// Destinations of the lines, Console by default
	static void set_output(LogOutput output);
	// Function receiving the lines for LogOutput::Callback. It is called from the logging thread.
	static void set_callback(std::function<void(const std::string&)> callback);
	// Format of the date written before each line, with the codes of strftime. Default "%F %T" (2026-01-31 14:05:09), followed
	// by the milliseconds when it ends with the seconds. An empty text removes the date. False if a code is unknown.
	static bool set_date_format(const std::string& format);
	// The current local date and time in this format
	static std::string now();

	// Starts the logging thread; path is the file used by LogOutput::File
	static void start(const std::string& path = "log.txt");
	// Writes the pending lines and stops the thread
	static void stop();

	static void log(std::string data);
	static void warning(std::string data);
	static void error(std::string data);
};
