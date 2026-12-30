#include "rdlit/data_txt.hpp"
#include <fstream>
#include <iterator>
#include <string_view>
#include <system_error>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace rdlit {
namespace {
bool validLabel(const std::string& label) {
    return !label.empty() && label.size()<=100 && label.find_first_of("\r\n=:") == std::string::npos;
}
bool readBytes(const std::filesystem::path& file,std::string& bytes) {
    std::ifstream in(file,std::ios::binary);
    if(!in)return false;
    bytes.assign(std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>());
    return in.good()||in.eof();
}
bool isHeading(std::string_view line) {
    return !line.empty() && line.front()!='-' && line.front()!=' ' && line.front()!='\t' &&
        line.find(':')==std::string_view::npos && line.find('=')==std::string_view::npos;
}
bool fieldValueStart(std::string_view line,const std::string& label,
                     const std::string& section,const std::string& currentSection,
                     std::size_t& valueStart) {
    valueStart=0;
    if(section.empty()) {
        if(line.empty()||line.front()=='-'||line.front()==' '||line.front()=='\t')return false;
    } else {
        if(currentSection!=section||line.substr(0,2)!="- ")return false;
        line.remove_prefix(2);
        valueStart=2;
    }
    const std::string colon=label+": ";
    const std::string equal=label+" = ";
    if(line.substr(0,colon.size())==colon){valueStart+=colon.size();return true;}
    if(line.substr(0,equal.size())==equal){valueStart+=equal.size();return true;}
    return false;
}
template<class Callback>
void scanLines(const std::string& bytes,Callback callback) {
    std::string section;
    for(std::size_t pos=0;pos<bytes.size();) {
        const auto newline=bytes.find('\n',pos);
        const auto end=newline==std::string::npos?bytes.size():newline;
        const auto contentEnd=end>pos&&bytes[end-1]=='\r'?end-1:end;
        const std::string_view line(bytes.data()+pos,contentEnd-pos);
        if(isHeading(line))section=std::string(line);
        callback(pos,contentEnd,line,section);
        pos=newline==std::string::npos?bytes.size():newline+1;
    }
}
}
DataTxtReadResult readDataTxtField(const std::filesystem::path& file,
    const std::string& fieldLabel,const std::string& section) {
    DataTxtReadResult result;
    if(!validLabel(fieldLabel)||section.find_first_of("\r\n")!=std::string::npos) {
        result.status=DataTxtPatchStatus::invalid;result.message="Invalid field label or section.";return result;
    }
    std::string bytes;
    if(!readBytes(file,bytes)){result.status=DataTxtPatchStatus::ioError;result.message="Cannot read data.txt.";return result;}
    std::size_t valueBegin=0,valueEnd=0,matches=0;
    scanLines(bytes,[&](std::size_t pos,std::size_t contentEnd,std::string_view line,const std::string& currentSection){
        std::size_t local=0;
        if(fieldValueStart(line,fieldLabel,section,currentSection,local)){
            ++matches;valueBegin=pos+local;valueEnd=contentEnd;
        }
    });
    if(matches==0){result.status=DataTxtPatchStatus::notFound;result.message="Field not found in requested scope.";return result;}
    if(matches>1){result.status=DataTxtPatchStatus::ambiguous;result.message="Multiple field occurrences in requested scope.";return result;}
    result.status=DataTxtPatchStatus::unchanged;result.value=bytes.substr(valueBegin,valueEnd-valueBegin);
    result.message="Field read successfully.";return result;
}
DataTxtContactResolution resolveDataTxtContactByExactName(
    const std::filesystem::path& contactsRoot,const std::string& fullName) {
    DataTxtContactResolution result;
    if(fullName.empty()||fullName.size()>300){result.status=DataTxtPatchStatus::invalid;result.message="A full contact name is required.";return result;}
    std::error_code ec;
    if(!std::filesystem::is_directory(contactsRoot,ec)||ec){result.status=DataTxtPatchStatus::ioError;result.message="Contacts root is unavailable.";return result;}
    for(std::filesystem::directory_iterator it(contactsRoot,std::filesystem::directory_options::skip_permission_denied,ec),end;
        it!=end&&!ec;it.increment(ec)){
        if(!it->is_directory(ec)||ec){ec.clear();continue;}
        const auto candidate=it->path()/"data.txt";
        if(!std::filesystem::is_regular_file(candidate,ec)||ec){ec.clear();continue;}
        const auto name=readDataTxtField(candidate,"Nombre");
        if(name.status==DataTxtPatchStatus::unchanged&&name.value==fullName){++result.matches;result.contactDirectory=it->path();}
    }
    if(ec){result.status=DataTxtPatchStatus::ioError;result.message="Contacts enumeration failed: "+ec.message();return result;}
    if(result.matches==0){result.status=DataTxtPatchStatus::notFound;result.message="No exact full-name match; no contact selected.";return result;}
    if(result.matches>1){result.status=DataTxtPatchStatus::ambiguous;result.contactDirectory.clear();result.message="Multiple contacts have the same full name; manual resolution required.";return result;}
    result.status=DataTxtPatchStatus::unchanged;result.message="Exactly one contact matched.";return result;
}
DataTxtPatchResult patchDataTxtField(const std::filesystem::path& file,
    const std::string& fieldLabel,const std::string& newValue,
    const std::string& expectedCurrentValue,const std::string& section) {
    DataTxtPatchResult result;
    if(!validLabel(fieldLabel)||newValue.size()>20000||newValue.find_first_of("\r\n")!=std::string::npos||
       section.find_first_of("\r\n")!=std::string::npos){
        result.status=DataTxtPatchStatus::invalid;result.message="Invalid field label, section or value.";return result;
    }
    std::string bytes;
    if(!readBytes(file,bytes)){result.status=DataTxtPatchStatus::ioError;result.message="Cannot read data.txt.";return result;}
    std::size_t foundStart=std::string::npos,foundEnd=0,valueStart=0,matches=0;
    scanLines(bytes,[&](std::size_t pos,std::size_t contentEnd,std::string_view line,const std::string& currentSection){
        std::size_t local=0;
        if(fieldValueStart(line,fieldLabel,section,currentSection,local)){
            ++matches;foundStart=pos;foundEnd=contentEnd;valueStart=local;
        }
    });
    if(matches==0){result.status=DataTxtPatchStatus::notFound;result.message="Field not found in requested scope; file unchanged.";return result;}
    if(matches>1){result.status=DataTxtPatchStatus::ambiguous;result.message="Multiple field occurrences; file unchanged.";return result;}
    result.previousValue=bytes.substr(foundStart+valueStart,foundEnd-(foundStart+valueStart));result.newValue=newValue;
    if(!expectedCurrentValue.empty()&&result.previousValue!=expectedCurrentValue){
        result.status=DataTxtPatchStatus::conflict;result.message="Current value differs from expected value; file unchanged.";return result;
    }
    if(result.previousValue==newValue){result.status=DataTxtPatchStatus::unchanged;result.message="Value already matches; file unchanged.";return result;}
    bytes.replace(foundStart+valueStart,foundEnd-(foundStart+valueStart),newValue);
    const auto temp=file.parent_path()/(file.filename().wstring()+L".rdlit-tmp");
    {
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);
        if(!out){result.status=DataTxtPatchStatus::ioError;result.message="Cannot create temporary file.";return result;}
        out.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));out.flush();
        if(!out){out.close();std::error_code ec;std::filesystem::remove(temp,ec);result.status=DataTxtPatchStatus::ioError;result.message="Temporary write failed; original preserved.";return result;}
    }
#ifdef _WIN32
    SetLastError(ERROR_SUCCESS);
    BOOL replaced=ReplaceFileW(file.c_str(),temp.c_str(),nullptr,REPLACEFILE_WRITE_THROUGH,nullptr,nullptr);
    const DWORD replaceError=replaced?ERROR_SUCCESS:GetLastError();
    if(!replaced&&replaceError==ERROR_FILE_NOT_FOUND&&GetFileAttributesW(file.c_str())==INVALID_FILE_ATTRIBUTES)
        replaced=MoveFileExW(temp.c_str(),file.c_str(),MOVEFILE_WRITE_THROUGH);
    if(!replaced){
        const DWORD error=GetLastError();std::error_code ec;std::filesystem::remove(temp,ec);
        result.status=DataTxtPatchStatus::ioError;
        result.message="Atomic replacement failed (Windows error "+std::to_string(error)+", ReplaceFile error "+std::to_string(replaceError)+").";return result;
    }
#else
    std::error_code ec;std::filesystem::rename(temp,file,ec);
    if(ec){std::filesystem::remove(temp,ec);result.status=DataTxtPatchStatus::ioError;result.message="Atomic replacement failed: "+ec.message();return result;}
#endif
    result.status=DataTxtPatchStatus::updated;result.message="Field updated; all other bytes preserved.";return result;
}
}