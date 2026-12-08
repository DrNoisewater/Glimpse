#include "library.hpp"
#include <cstdlib>
#include <iostream>
using namespace glimpse;
int checks=0;
void expect(bool condition,const char* label) {
    ++checks; if(!condition) { std::cerr<<"FAILED: "<<label<<'\n'; std::exit(1); }
}
int main() {
    constexpr int64_t now=1'800'000'000, day=86400;
    constexpr uint64_t MB=1024*1024;
    std::vector<CaptureInfo> all{
        {L"Glimpse 2026-12-08 Bug.mp4",2*MB,now-3600,4.2},
        {L"Glimpse 2026-12-03 Demo.mp4",40*MB,now-5*day,95},
        {L"Glimpse 2026-10-01 Long.mp4",400*MB,now-60*day,900},
        {L"Glimpse 2026-11-20 Unknown.mp4",12*MB,now-18*day,-1},
    };
    CaptureFilter f;
    expect(filterAndSort(all,f,now,SortKey::Date,true)==std::vector<size_t>{0,1,3,2},"newest first by default");
    expect(filterAndSort(all,f,now,SortKey::Date,false)==std::vector<size_t>{2,3,1,0},"oldest first");
    expect(filterAndSort(all,f,now,SortKey::Size,true)==std::vector<size_t>{2,1,3,0},"largest first");
    expect(filterAndSort(all,f,now,SortKey::Length,false).front()==3,"unknown length sorts as shortest");
    expect(filterAndSort(all,f,now,SortKey::Name,false)==std::vector<size_t>{2,3,1,0},"name order");
    f.text=L"demo"; expect(filterAndSort(all,f,now,SortKey::Date,true)==std::vector<size_t>{1},"case-insensitive search");
    f.text=L"nothing"; expect(filterAndSort(all,f,now,SortKey::Date,true).empty(),"search with no match");
    f={}; f.age=AgeFilter::Day; expect(filterAndSort(all,f,now,SortKey::Date,true)==std::vector<size_t>{0},"last 24 hours");
    f.age=AgeFilter::Week; expect(filterAndSort(all,f,now,SortKey::Date,true)==std::vector<size_t>{0,1},"last 7 days");
    f.age=AgeFilter::OlderWeek; expect(filterAndSort(all,f,now,SortKey::Date,true)==std::vector<size_t>{3,2},"older than 7 days");
    f.age=AgeFilter::OlderMonth; expect(filterAndSort(all,f,now,SortKey::Date,true)==std::vector<size_t>{2},"older than 30 days");
    f={}; f.size=SizeFilter::Under10; expect(filterAndSort(all,f,now,SortKey::Date,true)==std::vector<size_t>{0},"under 10 MB");
    f.size=SizeFilter::From10To100; expect(filterAndSort(all,f,now,SortKey::Date,true)==std::vector<size_t>{1,3},"10 to 100 MB");
    f.size=SizeFilter::Over100; expect(filterAndSort(all,f,now,SortKey::Date,true)==std::vector<size_t>{2},"over 100 MB");
    f={}; f.length=LengthFilter::Under10s; expect(filterAndSort(all,f,now,SortKey::Date,true)==std::vector<size_t>{0},"under 10 seconds, unknown excluded");
    f.length=LengthFilter::From1To5m; expect(filterAndSort(all,f,now,SortKey::Date,true)==std::vector<size_t>{1},"1 to 5 minutes");
    f.length=LengthFilter::Over5m; f.age=AgeFilter::OlderMonth; expect(filterAndSort(all,f,now,SortKey::Date,true)==std::vector<size_t>{2},"combined filters");
    expect(formatSize(1000)==L"1 KB","small size");
    expect(formatSize(5*MB/2)==L"2.5 MB","megabytes");
    expect(formatSize(3ull*1024*MB)==L"3.00 GB","gigabytes");
    expect(formatLength(4.4)==L"0:04"&&formatLength(95)==L"1:35"&&formatLength(3725)==L"1:02:05","lengths");
    expect(formatLength(-1)==L"—","unknown length");
    std::cout<<checks<<" library checks passed\n";
}
