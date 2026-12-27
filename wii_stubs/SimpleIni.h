#ifndef WII_SIMPLEINI_STUB_H
#define WII_SIMPLEINI_STUB_H

#include <string>
#include <map>
#include <set>

typedef int SI_Error;

class CSimpleIniA
{
public:
    // Like the real library, section and key names ignore ASCII case.
    struct NoCase
    {
        static unsigned char lower(unsigned char c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
        bool operator()(const std::string& a, const std::string& b) const
        {
            const size_t n = a.size() < b.size() ? a.size() : b.size();
            for(size_t i = 0; i < n; ++i)
            {
                const unsigned char x = lower(a[i]), y = lower(b[i]);
                if(x != y) return x < y;
            }
            return a.size() < b.size();
        }
    };
    typedef std::map<std::string, std::string, NoCase> KeyMap;
    typedef std::map<std::string, KeyMap, NoCase> SectionMap;

    struct Entry {
        std::string pItem;
        bool operator<(const Entry& o) const { return pItem < o.pItem; }
    };

    typedef std::set<Entry> TNamesDepend;

    CSimpleIniA() {}

    void Reset() { mData.clear(); }

    SI_Error LoadData(const char* data, size_t len)
    {
        mData.clear();
        if(!data || len == 0)
            return 0;
        std::string curSection;
        size_t pos = 0;
        while(pos < len)
        {
            size_t eol = pos;
            while(eol < len && data[eol] != '\n')
                ++eol;
            std::string line(data + pos, eol - pos);
            pos = (eol < len) ? (eol + 1) : len;
            while(!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == ' ' || line[line.size() - 1] == '\t'))
                line.erase(line.size() - 1);
            size_t start = 0;
            while(start < line.size() && (line[start] == ' ' || line[start] == '\t'))
                ++start;
            if(start >= line.size())
                continue;
            if(line[start] == ';' || line[start] == '#')
                continue;
            if(line[start] == '[')
            {
                size_t end = line.find(']', start + 1);
                if(end != std::string::npos)
                {
                    std::string sec = line.substr(start + 1, end - start - 1);
                    size_t a = 0;
                    while(a < sec.size() && (sec[a] == ' ' || sec[a] == '\t'))
                        ++a;
                    size_t b = sec.size();
                    while(b > a && (sec[b - 1] == ' ' || sec[b - 1] == '\t'))
                        --b;
                    curSection = sec.substr(a, b - a);
                }
                continue;
            }
            size_t eq = line.find('=', start);
            if(eq == std::string::npos)
                eq = line.find(':', start);
            if(eq == std::string::npos)
                continue;
            std::string key = line.substr(start, eq - start);
            size_t kb = key.size();
            while(kb > 0 && (key[kb - 1] == ' ' || key[kb - 1] == '\t'))
                --kb;
            key.erase(kb);
            std::string value = line.substr(eq + 1);
            size_t va = 0;
            while(va < value.size() && (value[va] == ' ' || value[va] == '\t'))
                ++va;
            size_t vb = value.size();
            while(vb > va && (value[vb - 1] == ' ' || value[vb - 1] == '\t'))
                --vb;
            value = value.substr(va, vb - va);
            if(value.size() >= 2 && value[0] == '"' && value[value.size() - 1] == '"')
                value = value.substr(1, value.size() - 2);
            mData[curSection][key] = value;
        }
        return 0;
    }

    template<typename StringLike>
    SI_Error Save(StringLike& out) const
    {
        out.clear();
        for (SectionMap::const_iterator s = mData.begin(); s != mData.end(); ++s) {
            if (!s->first.empty()) {
                out += "[" + s->first + "]\n";
            }
            for (KeyMap::const_iterator kv = s->second.begin(); kv != s->second.end(); ++kv) {
                out += kv->first + "=" + kv->second + "\n";
            }
            out += "\n";
        }
        return 0;
    }

    const char* GetValue(const char* section, const char* key, const char* def = "") const
    {
        std::string s = section ? section : "";
        std::string k = key ? key : "";
        SectionMap::const_iterator itS = mData.find(s);
        if (itS == mData.end()) {
            return def;
        }
        KeyMap::const_iterator itK = itS->second.find(k);
        if (itK == itS->second.end()) {
            return def;
        }
        return itK->second.c_str();
    }

    SI_Error SetValue(const char* section, const char* key, const char* value)
    {
        std::string s = section ? section : "";
        std::string k = key ? key : "";
        std::string v = value ? value : "";
        mData[s][k] = v;
        return 0;
    }

    SI_Error GetAllSections(TNamesDepend& out) const
    {
        out.clear();
        for (SectionMap::const_iterator s = mData.begin(); s != mData.end(); ++s) {
            Entry e;
            e.pItem = s->first;
            out.insert(e);
        }
        return 0;
    }

    SI_Error GetAllKeys(const char* section, TNamesDepend& out) const
    {
        out.clear();
        std::string s = section ? section : "";
        SectionMap::const_iterator itS = mData.find(s);
        if (itS == mData.end()) {
            return 0;
        }
        for (KeyMap::const_iterator k = itS->second.begin(); k != itS->second.end(); ++k) {
            Entry e;
            e.pItem = k->first;
            out.insert(e);
        }
        return 0;
    }

private:
    SectionMap mData;
};

#endif
