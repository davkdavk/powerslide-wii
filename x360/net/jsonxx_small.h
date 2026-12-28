// As much of jsonxx (github.com/hjiang/jsonxx) as the game's network code uses, small enough for a console.
#pragma once
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace jsonxx
{
    typedef double Number;
    typedef bool Boolean;
    typedef std::string String;
    class Object;
    class Array;

    namespace detail
    {
        enum Kind { Null, IsNumber, IsBoolean, IsString, IsObject, IsArray };

        struct Value
        {
            Kind kind = Null;
            double number = 0.0;
            std::string string;
            std::shared_ptr<Object> object;
            std::shared_ptr<Array> array;
        };

        inline void quote(std::string& out, const std::string& s)
        {
            out += '"';
            for(size_t i = 0; i < s.size(); ++i)
            {
                const unsigned char c = s[i];
                if(c == '"' || c == '\\') { out += '\\'; out += static_cast<char>(c); }
                else if(c < 32)
                {
                    char code[8];
                    snprintf(code, sizeof(code), "\\u%04x", c);
                    out += code;
                }
                else out += static_cast<char>(c);
            }
            out += '"';
        }

        void write(std::string& out, const Value& v);
        bool read(const char*& at, const char* end, Value& v, int depth);

        inline void skip(const char*& at, const char* end) { while(at < end && (*at == ' ' || *at == '\n' || *at == '\r' || *at == '\t')) ++at; }

        inline void utf8(std::string& out, unsigned code)
        {
            if(code < 0x80) out += static_cast<char>(code);
            else if(code < 0x800) { out += static_cast<char>(0xC0 | code >> 6); out += static_cast<char>(0x80 | (code & 63)); }
            else { out += static_cast<char>(0xE0 | code >> 12); out += static_cast<char>(0x80 | (code >> 6 & 63)); out += static_cast<char>(0x80 | (code & 63)); }
        }

        inline bool readString(const char*& at, const char* end, std::string& out)
        {
            out.clear();
            if(at >= end || *at != '"') return false;
            for(++at; at < end && *at != '"'; ++at)
            {
                if(*at != '\\') { out += *at; continue; }
                if(++at >= end) return false;
                switch(*at)
                {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case 'r': out += '\r'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u':
                {
                    if(end - at < 5) return false;
                    const char digits[5] = {at[1], at[2], at[3], at[4], 0};
                    utf8(out, static_cast<unsigned>(strtoul(digits, NULL, 16)));
                    at += 4;
                    break;
                }
                default: out += *at; break;
                }
            }
            if(at >= end) return false;
            ++at;
            return true;
        }
    }

    class Array
    {
    public:
        bool parse(const std::string& text);
        size_t size() const { return mValues.size(); }
        template <typename T> T get(size_t index) const;
        Array& operator<<(const Object& value);
        std::string json() const { detail::Value v; std::string out; v.kind = detail::IsArray; v.array = std::make_shared<Array>(*this); detail::write(out, v); return out; }
        std::vector<detail::Value> mValues;
    };

    class Object
    {
    public:
        bool parse(const std::string& text)
        {
            const char* at = text.c_str();
            detail::Value v;
            if(!detail::read(at, at + text.size(), v, 0) || v.kind != detail::IsObject) return false;
            *this = *v.object;
            return true;
        }
        template <typename T> bool has(const std::string& key) const;
        template <typename T> T get(const std::string& key) const { return get<T>(key, T()); }
        template <typename T> T get(const std::string& key, const T& otherwise) const;

        // A key, then its value.
        Object& operator<<(const std::string& value) { if(!mHaveKey) { mKey = value; mHaveKey = true; return *this; } detail::Value v; v.kind = detail::IsString; v.string = value; return add(v); }
        Object& operator<<(const char* value) { return *this << std::string(value); }
        Object& operator<<(bool value) { detail::Value v; v.kind = detail::IsBoolean; v.number = value ? 1.0 : 0.0; return add(v); }
        Object& operator<<(double value) { detail::Value v; v.kind = detail::IsNumber; v.number = value; return add(v); }
        Object& operator<<(float value) { return *this << static_cast<double>(value); }
        Object& operator<<(int value) { return *this << static_cast<double>(value); }
        Object& operator<<(unsigned value) { return *this << static_cast<double>(value); }
        Object& operator<<(long value) { return *this << static_cast<double>(value); }
        Object& operator<<(unsigned long value) { return *this << static_cast<double>(value); }
        Object& operator<<(long long value) { return *this << static_cast<double>(value); }
        Object& operator<<(unsigned long long value) { return *this << static_cast<double>(value); }
        Object& operator<<(const Object& value) { detail::Value v; v.kind = detail::IsObject; v.object = std::make_shared<Object>(value); return add(v); }
        Object& operator<<(const Array& value) { detail::Value v; v.kind = detail::IsArray; v.array = std::make_shared<Array>(value); return add(v); }
        std::string json() const { detail::Value v; std::string out; v.kind = detail::IsObject; v.object = std::make_shared<Object>(*this); detail::write(out, v); return out; }

        const detail::Value* find(const std::string& key) const
        {
            for(size_t i = 0; i < mValues.size(); ++i)
                if(mValues[i].first == key) return &mValues[i].second;
            return NULL;
        }
        Object& add(const detail::Value& v) { if(mHaveKey) mValues.push_back(std::make_pair(mKey, v)); mHaveKey = false; return *this; }
        std::vector<std::pair<std::string, detail::Value> > mValues;
        std::string mKey;
        bool mHaveKey = false;
    };

    namespace detail
    {
        template <typename T> struct As;
        template <> struct As<double> { static bool is(const Value& v) { return v.kind == IsNumber; } static double get(const Value& v) { return v.number; } };
        template <> struct As<bool> { static bool is(const Value& v) { return v.kind == IsBoolean; } static bool get(const Value& v) { return v.number != 0.0; } };
        template <> struct As<std::string> { static bool is(const Value& v) { return v.kind == IsString; } static std::string get(const Value& v) { return v.string; } };
        template <> struct As<Object> { static bool is(const Value& v) { return v.kind == IsObject; } static Object get(const Value& v) { return *v.object; } };
        template <> struct As<Array> { static bool is(const Value& v) { return v.kind == IsArray; } static Array get(const Value& v) { return *v.array; } };

        inline void write(std::string& out, const Value& v)
        {
            switch(v.kind)
            {
            case Null: out += "null"; break;
            case IsBoolean: out += v.number != 0.0 ? "true" : "false"; break;
            case IsString: quote(out, v.string); break;
            case IsNumber:
            {
                char text[40];
                // Whole numbers as such, up to milliseconds since 1970.
                if(!(v.number - v.number == 0.0)) snprintf(text, sizeof(text), "0");
                else if(v.number == floor(v.number) && fabs(v.number) < 1e15) snprintf(text, sizeof(text), "%.0f", v.number);
                else snprintf(text, sizeof(text), "%.7g", v.number);
                out += text;
                break;
            }
            case IsObject:
                out += '{';
                for(size_t i = 0; i < v.object->mValues.size(); ++i)
                {
                    if(i) out += ',';
                    quote(out, v.object->mValues[i].first);
                    out += ':';
                    write(out, v.object->mValues[i].second);
                }
                out += '}';
                break;
            case IsArray:
                out += '[';
                for(size_t i = 0; i < v.array->mValues.size(); ++i)
                {
                    if(i) out += ',';
                    write(out, v.array->mValues[i]);
                }
                out += ']';
                break;
            }
        }

        inline bool read(const char*& at, const char* end, Value& v, int depth)
        {
            skip(at, end);
            if(at >= end || depth > 16) return false;
            if(*at == '"') { v.kind = IsString; return readString(at, end, v.string); }
            if(*at == '{')
            {
                v.kind = IsObject;
                v.object = std::make_shared<Object>();
                for(++at;;)
                {
                    skip(at, end);
                    if(at < end && *at == '}') { ++at; return true; }
                    v.object->mValues.push_back(std::make_pair(std::string(), Value()));
                    std::pair<std::string, Value>& entry = v.object->mValues.back();
                    if(!readString(at, end, entry.first)) return false;
                    skip(at, end);
                    if(at >= end || *at++ != ':' || !read(at, end, entry.second, depth + 1)) return false;
                    skip(at, end);
                    if(at < end && *at == ',') ++at;
                    else if(at >= end || *at != '}') return false;
                }
            }
            if(*at == '[')
            {
                v.kind = IsArray;
                v.array = std::make_shared<Array>();
                for(++at;;)
                {
                    skip(at, end);
                    if(at < end && *at == ']') { ++at; return true; }
                    v.array->mValues.push_back(Value());
                    if(!read(at, end, v.array->mValues.back(), depth + 1)) return false;
                    skip(at, end);
                    if(at < end && *at == ',') ++at;
                    else if(at >= end || *at != ']') return false;
                }
            }
            const size_t left = end - at;
            if(left >= 4 && std::string(at, 4) == "true") { v.kind = IsBoolean; v.number = 1.0; at += 4; return true; }
            if(left >= 5 && std::string(at, 5) == "false") { v.kind = IsBoolean; v.number = 0.0; at += 5; return true; }
            if(left >= 4 && std::string(at, 4) == "null") { v.kind = Null; at += 4; return true; }
            char* after = NULL;
            v.kind = IsNumber;
            v.number = strtod(at, &after);
            if(after == at || after > end) return false;
            at = after;
            return true;
        }
    }

    template <typename T> bool Object::has(const std::string& key) const { const detail::Value* v = find(key); return v && detail::As<T>::is(*v); }
    template <typename T> T Object::get(const std::string& key, const T& otherwise) const { const detail::Value* v = find(key); return v && detail::As<T>::is(*v) ? detail::As<T>::get(*v) : otherwise; }
    template <typename T> T Array::get(size_t index) const { return index < mValues.size() && detail::As<T>::is(mValues[index]) ? detail::As<T>::get(mValues[index]) : T(); }
    inline Array& Array::operator<<(const Object& value) { detail::Value v; v.kind = detail::IsObject; v.object = std::make_shared<Object>(value); mValues.push_back(v); return *this; }
    inline bool Array::parse(const std::string& text)
    {
        const char* at = text.c_str();
        detail::Value v;
        if(!detail::read(at, at + text.size(), v, 0) || v.kind != detail::IsArray) return false;
        *this = *v.array;
        return true;
    }
}
