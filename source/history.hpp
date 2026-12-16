#pragma once
#include <cstdio>
#include <string>
#include <vector>
#include <algorithm>

namespace history {
inline constexpr auto path="sdmc:/config/onyxshell/notifications.txt";
struct Message { std::string stamp, message; };
inline std::vector<Message> read() {
    std::vector<Message> out;
    if (FILE* f=fopen(path,"rb")) {
        char line[1024];
        while (fgets(line,sizeof line,f)) {
            std::string value=line;
            const size_t tab=value.find('\t');
            if (tab==std::string::npos || value.back()!='\n') continue;
            value.pop_back();
            out.push_back({value.substr(0,tab),value.substr(tab+1)});
            if (out.size()>32) out.erase(out.begin());
        }
        fclose(f);
    }
    return out;
}
inline void append(const std::string& stamp, std::string text) {
    for (auto& ch:text) if (ch=='\r' || ch=='\n' || ch=='\t') ch=' ';
    if (text.empty() || text.size()>960) return;
    auto recent=read();
    if (recent.size()==32) recent.erase(recent.begin());
    recent.push_back({stamp,std::move(text)});
    if (FILE* f=fopen(path,"wb")) {
        for (const auto& e:recent) fprintf(f,"%s\t%s\n",e.stamp.c_str(),e.message.c_str());
        fclose(f);
    }
}
}
