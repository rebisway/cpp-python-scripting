// pyhost - the values exchanged between C++ and Python
// Copyright (C) 2026 Thomas Gourgnier
// SPDX-License-Identifier: MIT

#pragma once

#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace pyhost
{
	// Thrown for a missing parameter, a wrong type or an unknown method: Python receives it as a RuntimeError
	struct Error : std::runtime_error
	{
		using std::runtime_error::runtime_error;
	};

	// A value: None, bool, integer, float, text, list or dictionary. JSON is only used inside the library.
	class Value
	{
	public:
		enum class Type { Null, Bool, Int, Double, String, Array, Object };

		Value() = default;
		Value(bool v) : _type(Type::Bool), _int(v) {}
		Value(int v) : _type(Type::Int), _int(v) {}
		Value(long long v) : _type(Type::Int), _int(v) {}
		Value(double v) : _type(Type::Double), _double(v) {}
		Value(const char* v) : _type(Type::String), _string(v) {}
		Value(std::string v) : _type(Type::String), _string(std::move(v)) {}

		// a list: Value::array({ 1, 2, 3 })
		static Value array(std::initializer_list<Value> items = {})
		{
			Value v;
			v._type = Type::Array;
			v._items = items;
			return v;
		}
		// a dictionary: Value::object().set("x", 1).set("y", 2)
		static Value object()
		{
			Value v;
			v._type = Type::Object;
			return v;
		}

		Value& push(Value item)
		{
			_type = Type::Array;
			_items.push_back(std::move(item));
			return *this;
		}
		Value& set(const std::string& key, Value item)
		{
			_type = Type::Object;
			for (size_t i = 0; i < _keys.size(); i++)
				if (_keys[i] == key)
				{
					_items[i] = std::move(item);
					return *this;
				}
			_keys.push_back(key);
			_items.push_back(std::move(item));
			return *this;
		}

		Type type() const { return _type; }
		bool is_null() const { return _type == Type::Null; }
		// elements of a list, values of a dictionary
		const std::vector<Value>& items() const { return _items; }
		// keys of a dictionary, in the same order as items()
		const std::vector<std::string>& keys() const { return _keys; }

		// Conversion of this value
		bool as_bool() const { expect(_type == Type::Bool, "a bool"); return _int != 0; }
		long long as_int64() const { expect(_type == Type::Int, "an integer"); return _int; }
		int as_int() const
		{
			const long long v = as_int64();
			expect(v >= INT_MIN && v <= INT_MAX, "a 32 bit integer");
			return (int)v;
		}
		double as_double() const
		{
			expect(_type == Type::Int || _type == Type::Double, "a number");
			return _type == Type::Int ? (double)_int : _double;
		}
		const std::string& as_string() const { expect(_type == Type::String, "a text"); return _string; }

		// Parameters of a dictionary, by name
		bool has(const std::string& name) const { return find(name) != nullptr; }
		const Value& get(const std::string& name) const
		{
			const Value* v = find(name);
			if (!v)
				throw Error("missing parameter '" + name + "'");
			return *v;
		}
		bool get_bool(const std::string& name) const { return named(name, &Value::as_bool); }
		int get_int(const std::string& name) const { return named(name, &Value::as_int); }
		long long get_int64(const std::string& name) const { return named(name, &Value::as_int64); }
		double get_double(const std::string& name) const { return named(name, &Value::as_double); }
		std::string get_string(const std::string& name) const { return named(name, &Value::as_string); }

		// JSON text of the value
		std::string dump() const
		{
			switch (_type)
			{
			case Type::Null: return "null";
			case Type::Bool: return _int ? "true" : "false";
			case Type::Int: return std::to_string(_int);
			case Type::Double:
			{
				if (std::isnan(_double))
					return "NaN";
				if (std::isinf(_double))
					return _double > 0 ? "Infinity" : "-Infinity";
				char b[32];
				snprintf(b, sizeof(b), "%.17g", _double);
				std::string s = b;
				if (s.find_first_of(".e") == std::string::npos)
					s += ".0";		// stays a float in Python
				return s;
			}
			case Type::String: return quote(_string);
			default:
			{
				const bool object = _type == Type::Object;
				std::string s = object ? "{" : "[";
				for (size_t i = 0; i < _items.size(); i++)
				{
					if (i)
						s += ",";
					if (object)
						s += quote(_keys[i]) + ":";
					s += _items[i].dump();
				}
				return s + (object ? "}" : "]");
			}
			}
		}

		// Reads a JSON text
		static Value parse(const std::string& text)
		{
			size_t p = 0;
			return read(text, p);
		}

	private:
		Type _type = Type::Null;
		long long _int = 0;
		double _double = 0.0;
		std::string _string;
		std::vector<std::string> _keys;
		std::vector<Value> _items;

		static void expect(bool ok, const char* what)
		{
			if (!ok)
				throw Error(std::string("the value is not ") + what);
		}

		const Value* find(const std::string& name) const
		{
			for (size_t i = 0; i < _keys.size(); i++)
				if (_keys[i] == name)
					return &_items[i];
			return nullptr;
		}

		// a conversion which names the parameter in its error message
		template <typename T>
		auto named(const std::string& name, T conversion) const
		{
			const Value& v = get(name);
			try
			{
				return (v.*conversion)();
			}
			catch (const Error& e)
			{
				throw Error("parameter '" + name + "': " + e.what());
			}
		}

		static std::string quote(const std::string& text)
		{
			std::string o = "\"";
			for (unsigned char c : text)
			{
				if (c == '"' || c == '\\')
				{
					o += '\\';
					o += (char)c;
				}
				else if (c < 0x20)
				{
					char b[8];
					snprintf(b, sizeof(b), "\\u%04x", c);
					o += b;
				}
				else
					o += (char)c;
			}
			return o + "\"";
		}

		static void skip(const std::string& s, size_t& p)
		{
			while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\n' || s[p] == '\r'))
				p++;
		}

		static bool eat(const std::string& s, size_t& p, char c)
		{
			skip(s, p);
			if (p >= s.size() || s[p] != c)
				return false;
			p++;
			return true;
		}

		static void require(const std::string& s, size_t& p, char c)
		{
			if (!eat(s, p, c))
				throw Error("invalid JSON");
		}

		static unsigned int hex4(const std::string& s, size_t& p)
		{
			if (p + 4 > s.size())
				throw Error("invalid JSON");
			const unsigned int c = (unsigned int)std::strtoul(s.substr(p, 4).c_str(), nullptr, 16);
			p += 4;
			return c;
		}

		static void put_utf8(std::string& out, unsigned int c)
		{
			if (c < 0x80) out += (char)c;
			else if (c < 0x800) { out += (char)(0xC0 | (c >> 6)); out += (char)(0x80 | (c & 0x3F)); }
			else if (c < 0x10000) { out += (char)(0xE0 | (c >> 12)); out += (char)(0x80 | ((c >> 6) & 0x3F)); out += (char)(0x80 | (c & 0x3F)); }
			else { out += (char)(0xF0 | (c >> 18)); out += (char)(0x80 | ((c >> 12) & 0x3F)); out += (char)(0x80 | ((c >> 6) & 0x3F)); out += (char)(0x80 | (c & 0x3F)); }
		}

		// reads the rest of a text, after the opening quote
		static std::string read_string(const std::string& s, size_t& p)
		{
			std::string out;
			while (p < s.size() && s[p] != '"')
			{
				if (s[p] != '\\')
				{
					out += s[p++];
					continue;
				}
				if (++p >= s.size())
					break;
				const char e = s[p++];
				switch (e)
				{
				case 'n': out += '\n'; break;
				case 't': out += '\t'; break;
				case 'r': out += '\r'; break;
				case 'b': out += '\b'; break;
				case 'f': out += '\f'; break;
				case 'u':
				{
					unsigned int c = hex4(s, p);
					if (c >= 0xD800 && c < 0xDC00 && s.compare(p, 2, "\\u") == 0)		// surrogate pair
					{
						p += 2;
						const unsigned int d = hex4(s, p);
						c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00);
					}
					put_utf8(out, c);
					break;
				}
				default: out += e;
				}
			}
			require(s, p, '"');
			return out;
		}

		static Value read(const std::string& s, size_t& p)
		{
			if (eat(s, p, '"'))
				return Value(read_string(s, p));
			if (eat(s, p, '{'))
			{
				Value v = object();
				if (eat(s, p, '}'))
					return v;
				do
				{
					require(s, p, '"');
					const std::string key = read_string(s, p);
					require(s, p, ':');
					v.set(key, read(s, p));
				} while (eat(s, p, ','));
				require(s, p, '}');
				return v;
			}
			if (eat(s, p, '['))
			{
				Value v = array();
				if (eat(s, p, ']'))
					return v;
				do
					v.push(read(s, p));
				while (eat(s, p, ','));
				require(s, p, ']');
				return v;
			}
			if (s.compare(p, 4, "true") == 0) { p += 4; return Value(true); }
			if (s.compare(p, 5, "false") == 0) { p += 5; return Value(false); }
			if (s.compare(p, 4, "null") == 0) { p += 4; return Value(); }
			const char* begin = s.c_str() + p;
			char* end = nullptr;
			const double d = std::strtod(begin, &end);
			if (end == begin)
				throw Error("invalid JSON");
			const std::string number(begin, (size_t)(end - begin));
			p += number.size();
			// digits only: an integer, unless it does not fit in 64 bits
			if (number.find_first_not_of("-0123456789") == std::string::npos)
			{
				errno = 0;
				const long long i = std::strtoll(number.c_str(), nullptr, 10);
				if (errno != ERANGE)
					return Value(i);
			}
			return Value(d);
		}
	};
}
