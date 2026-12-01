// A small logger writing from a dedicated thread
// Copyright (C) 2026 Thomas Gourgnier
// SPDX-License-Identifier: MIT

#include "logger.h"
#include "pyhost_date.h"
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <queue>
#include <thread>

// _mutex protects everything below; the writing itself is done without it, so the callers are not blocked by the disk
static std::mutex _mutex;
static std::condition_variable _wake;
static std::queue<std::string> _queue;
static std::thread _thread;
static bool _stop = false;
static LogOutput _output = LogOutput::Console;
static std::function<void(const std::string&)> _callback;
static pyhost::DateFormat _date;

static bool has(LogOutput set, LogOutput flag)
{
	return (static_cast<int>(set) & static_cast<int>(flag)) != 0;
}

static void loop(std::string path)
{
	std::ofstream file;
	std::unique_lock<std::mutex> lock(_mutex);
	while (!_stop || !_queue.empty())
	{
		_wake.wait(lock, [] { return _stop || !_queue.empty(); });
		std::queue<std::string> batch;
		batch.swap(_queue);
		const LogOutput output = _output;
		const auto callback = _callback;
		lock.unlock();

		if (has(output, LogOutput::File) && !file.is_open() && !batch.empty())
			file.open(std::filesystem::u8path(path), std::ios::app);
		for (; !batch.empty(); batch.pop())
		{
			const std::string& line = batch.front();
			if (has(output, LogOutput::File))
				file << line << '\n';
			if (has(output, LogOutput::Console))
				std::cout << line << '\n';
			if (has(output, LogOutput::Callback) && callback)
				callback(line);
		}
		file.flush();
		std::cout.flush();

		lock.lock();
	}
}

void Logger::set_output(LogOutput output)
{
	std::lock_guard<std::mutex> lock(_mutex);
	_output = output;
}

void Logger::set_callback(std::function<void(const std::string&)> callback)
{
	std::lock_guard<std::mutex> lock(_mutex);
	_callback = std::move(callback);
}

void Logger::start(const std::string& path)
{
	if (_thread.joinable())
		return;
	_stop = false;
	_thread = std::thread(loop, path);
}

void Logger::stop()
{
	if (!_thread.joinable())
		return;
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_stop = true;
	}
	_wake.notify_one();
	_thread.join();
}

bool Logger::set_date_format(const std::string& format)
{
	std::lock_guard<std::mutex> lock(_mutex);
	return _date.set(format);
}

std::string Logger::now()
{
	std::lock_guard<std::mutex> lock(_mutex);
	return _date.now();
}

void Logger::log(std::string data)
{
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_queue.push(_date.prefix(data));
	}
	_wake.notify_one();
}

void Logger::warning(std::string data)
{
	log("[WARNING]: " + data);
}

void Logger::error(std::string data)
{
	log("[ERROR]: " + data);
}
