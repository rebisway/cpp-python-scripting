// pyhost - the date and time written before the lines of the output
// Copyright (C) 2026 Thomas Gourgnier
// SPDX-License-Identifier: MIT

#pragma once

#include <chrono>
#include <cstdio>
#include <ctime>
#include <string>

namespace pyhost
{
	// A format with the codes of strftime. Default "%F %T" (2026-01-31 14:05:09.250): the milliseconds follow
	// when the format ends with the seconds. An empty format gives no date. Not protected against concurrent changes.
	class DateFormat
	{
	public:
		// False if a code is unknown: the format is then unchanged
		bool set(const std::string& format)
		{
			// strftime stops the program on an unknown code: they are checked here
			const std::string codes = "aAbBcCdDeFgGhHIjmMnprRStTuUVwWxXyYzZ%";
			for (size_t i = 0; i < format.size(); i++)
			{
				if (format[i] != '%')
					continue;
				if (++i >= format.size() || codes.find(format[i]) == std::string::npos)
					return false;
			}
			_format = format;
			return true;
		}

		// The current local date and time
		std::string now() const
		{
			if (_format.empty())
				return "";
			const auto time = std::chrono::system_clock::now();
			const auto second = std::chrono::floor<std::chrono::seconds>(time);
			const std::time_t t = std::chrono::system_clock::to_time_t(second);
			std::tm local = {};
#ifdef _WIN32
			localtime_s(&local, &t);
#else
			localtime_r(&t, &local);
#endif
			char text[128] = {};
			std::strftime(text, sizeof(text), _format.c_str(), &local);
			std::string result = text;
			if (ends_with("%T") || ends_with("%S"))
			{
				char fraction[8] = {};
				snprintf(fraction, sizeof(fraction), ".%03d", (int)std::chrono::duration_cast<std::chrono::milliseconds>(time - second).count());
				result += fraction;
			}
			return result;
		}

		// "date: line", or the line alone without a date
		std::string prefix(const std::string& line) const
		{
			const std::string date = now();
			return date.empty() ? line : date + ": " + line;
		}

	private:
		std::string _format = "%F %T";

		bool ends_with(const char* code) const
		{
			return _format.size() >= 2 && _format.compare(_format.size() - 2, 2, code) == 0;
		}
	};
}
