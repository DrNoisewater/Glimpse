#pragma once
// Portable logic for the Recent captures dashboard: filtering, sorting and
// formatting. No Windows headers, so it is unit-tested on any platform.
#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <string>
#include <vector>

namespace glimpse {
struct CaptureInfo {
    std::wstring name;     // file name shown in the list
    uint64_t bytes{};
    int64_t modified{};    // seconds since the Unix epoch
    double seconds=-1;     // video length; negative when unknown
};
// The order of each enum matches the dashboard's drop-down lists.
enum class AgeFilter { Any, Day, Week, Month, OlderWeek, OlderMonth };
enum class SizeFilter { Any, Under10, From10To100, Over100 };
enum class LengthFilter { Any, Under10s, Under1m, From1To5m, Over5m };
enum class SortKey { Name, Date, Length, Size };
struct CaptureFilter {
    std::wstring text;
    AgeFilter age=AgeFilter::Any;
    SizeFilter size=SizeFilter::Any;
    LengthFilter length=LengthFilter::Any;
};

inline std::wstring lowered(std::wstring s) {
    for(auto& c:s) c=wchar_t(std::towlower(c));
    return s;
}
inline bool matches(const CaptureInfo& c,const CaptureFilter& f,int64_t now) {
    if(!f.text.empty() && lowered(c.name).find(lowered(f.text))==std::wstring::npos) return false;
    constexpr int64_t Day=86400;
    const int64_t age=now-c.modified;
    switch(f.age) {
    case AgeFilter::Any: break;
    case AgeFilter::Day: if(age>Day) return false; break;
    case AgeFilter::Week: if(age>7*Day) return false; break;
    case AgeFilter::Month: if(age>30*Day) return false; break;
    case AgeFilter::OlderWeek: if(age<=7*Day) return false; break;
    case AgeFilter::OlderMonth: if(age<=30*Day) return false; break;
    }
    constexpr uint64_t MB=1024*1024;
    switch(f.size) {
    case SizeFilter::Any: break;
    case SizeFilter::Under10: if(c.bytes>=10*MB) return false; break;
    case SizeFilter::From10To100: if(c.bytes<10*MB||c.bytes>100*MB) return false; break;
    case SizeFilter::Over100: if(c.bytes<=100*MB) return false; break;
    }
    if(f.length!=LengthFilter::Any) {
        if(c.seconds<0) return false; // unknown length only shows under "Any length"
        switch(f.length) {
        case LengthFilter::Any: break;
        case LengthFilter::Under10s: if(c.seconds>=10) return false; break;
        case LengthFilter::Under1m: if(c.seconds>=60) return false; break;
        case LengthFilter::From1To5m: if(c.seconds<60||c.seconds>300) return false; break;
        case LengthFilter::Over5m: if(c.seconds<=300) return false; break;
        }
    }
    return true;
}
// Returns indices into `all` of the captures that pass the filter, in display order.
inline std::vector<size_t> filterAndSort(const std::vector<CaptureInfo>& all,const CaptureFilter& f,int64_t now,SortKey key,bool descending) {
    std::vector<size_t> shown;
    for(size_t i=0;i<all.size();++i) if(matches(all[i],f,now)) shown.push_back(i);
    auto less=[&](size_t a,size_t b) {
        const auto& x=all[a]; const auto& y=all[b];
        switch(key) {
        case SortKey::Name: { auto lx=lowered(x.name), ly=lowered(y.name); if(lx!=ly) return lx<ly; break; }
        case SortKey::Date: if(x.modified!=y.modified) return x.modified<y.modified; break;
        case SortKey::Length: if(x.seconds!=y.seconds) return x.seconds<y.seconds; break;
        case SortKey::Size: if(x.bytes!=y.bytes) return x.bytes<y.bytes; break;
        }
        return x.modified<y.modified; // ties: older first, so the reverse puts newest first
    };
    std::stable_sort(shown.begin(),shown.end(),[&](size_t a,size_t b){ return descending?less(b,a):less(a,b); });
    return shown;
}
inline std::wstring formatSize(uint64_t bytes) {
    wchar_t text[32];
    if(bytes<1024*1024) swprintf(text,32,L"%llu KB",static_cast<unsigned long long>((bytes+1023)/1024));
    else if(bytes<1024ull*1024*1024) swprintf(text,32,L"%.1f MB",double(bytes)/1048576.);
    else swprintf(text,32,L"%.2f GB",double(bytes)/1073741824.);
    return text;
}
inline std::wstring formatLength(double seconds) {
    if(seconds<0) return L"—";
    int s=int(seconds+.5); wchar_t text[32];
    if(s>=3600) swprintf(text,32,L"%d:%02d:%02d",s/3600,s/60%60,s%60);
    else swprintf(text,32,L"%d:%02d",s/60,s%60);
    return text;
}
}
