#pragma once
#include <string>
#include <cctype>

namespace gameini {
inline std::string trim(std::string s) {
    const auto a=s.find_first_not_of(" \t\r\n");
    return a==s.npos ? "" : s.substr(a,s.find_last_not_of(" \t\r\n")-a+1);
}
inline std::string lower(std::string s) {
    for (char& c:s) c=char(std::tolower((unsigned char)c));
    return s;
}

// Only touch override_language within [override_config]. Keep unrelated lines byte-for-byte.
inline std::string language(std::string& ini,const std::string* set=nullptr) {
    const std::string eol=ini.find("\r\n")==ini.npos ? "\n" : "\r\n";
    size_t p=ini.compare(0,3,"\xef\xbb\xbf")==0 ? 3 : 0;
    std::string out=ini.substr(0,p), current;
    bool section=false, found=false;
    while (p<ini.size()) {
        auto end=ini.find('\n',p);
        end=end==ini.npos ? ini.size() : end+1;
        auto line=ini.substr(p,end-p);
        p=end;
        auto code=trim(line.substr(0,line.find_first_of(";#")));
        if (!code.empty() && code[0]=='[') {
            section=lower(code)=="[override_config]";
            out+=line;
            if (section && set && !set->empty() && !found) {
                if (out.back()!='\n') out+=eol;
                out+="override_language="+*set+eol;
                found=true;
            }
            continue;
        }
        auto eq=code.find('=');
        if (section && eq!=code.npos && lower(trim(code.substr(0,eq)))=="override_language") {
            current=trim(code.substr(eq+1));
            if (set) {
                auto comment=line.find_first_of(";#");
                if (comment!=line.npos) out+=line.substr(comment);
                continue;
            }
        }
        out+=line;
    }
    if (set) {
        if (!found && !set->empty()) {
            if (!out.empty() && out.back()!='\n') out+=eol;
            out+="[override_config]"+eol+"override_language="+*set+eol;
        }
        ini.swap(out);
    }
    return current;
}
}
