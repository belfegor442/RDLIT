#include "rdlit/contacts.hpp"
#include "rdlit/dossier.hpp"
#include <algorithm>
#include <chrono>
#include <cctype>
#include <fstream>
#include <iomanip>
#include <ctime>
#include <map>
#include <sstream>
#include <system_error>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace rdlit {
namespace fs = std::filesystem;
namespace {
std::string encode(const std::string& in) {
    std::string out;
    for (char c : in) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else out.push_back(c);
    }
    return out;
}
bool decode(const std::string& in, std::string& out) {
    out.clear();
    for (std::size_t i=0;i<in.size();++i) {
        if (in[i] != '\\') { out.push_back(in[i]); continue; }
        if (++i >= in.size()) return false;
        switch(in[i]) {
        case '\\': out.push_back('\\'); break;
        case 'n': out.push_back('\n'); break;
        case 'r': out.push_back('\r'); break;
        case 't': out.push_back('\t'); break;
        default: return false;
        }
    }
    return true;
}
std::string lower(std::string s) {
    std::transform(s.begin(),s.end(),s.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
    return s;
}
std::string directorySlug(const std::string& name) {
    std::string slug; bool separator=false;
    for(unsigned char c:name) {
        if((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')) {
            if(separator&&!slug.empty()) slug.push_back('-');
            slug.push_back(static_cast<char>(c)); separator=false;
        } else separator=true;
        if(slug.size()>=48) break;
    }
    while(!slug.empty()&&slug.back()=='-') slug.pop_back();
    return slug.empty()?"Contact":slug;
}
std::string nowUtc() {
    const auto now=std::chrono::system_clock::now();
    const auto t=std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm,&t);
#else
    gmtime_r(&t,&tm);
#endif
    std::ostringstream o; o<<std::put_time(&tm,"%Y-%m-%dT%H:%M:%SZ"); return o.str();
}
bool validId(const std::string& id) {
    if (id.size()<3 || id.size()>80 || id.rfind("P-",0)!=0) return false;
    return std::all_of(id.begin(),id.end(),[](unsigned char c){return std::isalnum(c)||c=='-'||c=='_';});
}
bool save(const fs::path& file,const PersonRecord& p,std::string& error) {
    const auto temp=file.parent_path()/(file.filename().string()+".tmp");
    {
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);
        if(!out){error="Cannot create temporary profile file.";return false;}
        out<<"RDLIT_PERSON_V1\n"
           <<"id="<<encode(p.id)<<"\n"
           <<"name="<<encode(p.name)<<"\n"
           <<"email="<<encode(p.email)<<"\n"
           <<"notes="<<encode(p.notes)<<"\n"
           <<"created_utc="<<encode(p.createdUtc)<<"\n"
           <<"updated_utc="<<encode(p.updatedUtc)<<"\n";
        out.flush();
        if(!out){error="Profile write failed; temporary file was not committed.";out.close();std::error_code ec;fs::remove(temp,ec);return false;}
    }
#ifdef _WIN32
    if(!MoveFileExW(temp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
        error="Atomic profile replacement failed (Windows error "+std::to_string(GetLastError())+").";
        std::error_code ec;fs::remove(temp,ec);return false;
    }
#else
    std::error_code ec;fs::rename(temp,file,ec);
    if(ec){error="Atomic profile replacement failed: "+ec.message();fs::remove(temp,ec);return false;}
#endif
    return true;
}
RecordResult load(const fs::path& file) {
    RecordResult r;
    std::ifstream in(file,std::ios::binary);
    if(!in){r.message="Profile not found or unreadable.";return r;}
    std::string line;
    if(!std::getline(in,line)||line!="RDLIT_PERSON_V1"){r.message="Unsupported or corrupt profile format.";return r;}
    std::map<std::string,std::string> values;
    while(std::getline(in,line)){
        const auto pos=line.find('=');
        if(pos==std::string::npos){r.message="Malformed profile line.";return r;}
        const auto key=line.substr(0,pos);
        if(values.count(key)){r.message="Duplicate profile field: "+key;return r;}
        std::string value;
        if(!decode(line.substr(pos+1),value)){r.message="Invalid escape sequence in profile.";return r;}
        values.emplace(key,std::move(value));
    }
    const char* keys[]={"id","name","email","notes","created_utc","updated_utc"};
    for(auto key:keys) if(!values.count(key)){r.message=std::string("Missing profile field: ")+key;return r;}
    r.person={values["id"],values["name"],values["email"],values["notes"],values["created_utc"],values["updated_utc"]};
    if(!validId(r.person.id)||r.person.name.empty()){r.message="Profile validation failed.";return r;}
    r.ok=true;r.message="Profile loaded.";return r;
}
RecordResult loadPersonDirectory(const fs::path& directory) {
    const fs::path metadata = directory / "profile.meta.txt";
    std::error_code ec;
    const bool metadataExists = fs::exists(metadata, ec);
    if (ec) return {false, "Could not inspect profile metadata: " + ec.message(), {}};
    if (metadataExists) return load(metadata);

    // One-time migration from RDLIT 0.4.x internal profile format.
    const fs::path legacy = directory / "profile.txt";
    auto result = load(legacy);
    if (!result.ok) return result;
    std::string error;
    if (!save(metadata, result.person, error)) {
        result.ok = false;
        result.message = "Legacy profile was readable but metadata migration failed: " + error;
    }
    return result;
}
}
RecordResult createPerson(const fs::path& root,const std::string& name,const std::string& email,const std::string& notes) {
    RecordResult r;
    if(name.empty()||name.size()>300||email.size()>500||notes.size()>20000){r.message="Invalid field length; name is required (max 300), email max 500, notes max 20000 bytes.";return r;}
    std::error_code ec;fs::create_directories(root,ec);
    if(ec){r.message="Cannot prepare Personas folder: "+ec.message();return r;}
    static unsigned long long seq=0;
    const auto stamp=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    PersonRecord p;
    p.id="P-"+std::to_string(stamp)+"-"+std::to_string(++seq);
    p.name=name;p.email=email;p.notes=notes;p.createdUtc=nowUtc();p.updatedUtc=p.createdUtc;
    const auto dir=root/(directorySlug(name)+"--"+p.id);
    if(!fs::create_directory(dir,ec)||ec){r.message="Could not allocate a unique record directory: "+ec.message();return r;}
    std::string error;
    if(!save(dir/"profile.meta.txt",p,error)){fs::remove_all(dir,ec);r.message=error;return r;}
    if(!refreshPersonDossier(root,p.id,error)){fs::remove_all(dir,ec);r.message="Could not render initial profile dossier: "+error;return r;}
    r.ok=true;r.message="Person record created.";r.person=std::move(p);return r;
}
RecordResult readPerson(const fs::path& root,const std::string& id) {
    if(!validId(id)) return {false,"Invalid person ID.",{}};
    const auto directory=personDirectoryPath(root,id);
    if(directory.empty()) return {false,"Person ID not found.",{}};
    auto result=loadPersonDirectory(directory);
    if(result.ok&&result.person.id!=id) {
        result.ok=false;
        result.message="Profile ID does not match its directory name; record rejected.";
    }
    return result;
}
RecordResult updatePerson(const fs::path& root,const std::string& id,const std::string& field,const std::string& value) {
    auto r=readPerson(root,id);if(!r.ok)return r;
    if(field=="name"){if(value.empty()||value.size()>300){r.ok=false;r.message="Name must contain 1-300 bytes.";return r;}r.person.name=value;}
    else if(field=="email"){if(value.size()>500){r.ok=false;r.message="Email exceeds 500 bytes.";return r;}r.person.email=value;}
    else if(field=="notes"){if(value.size()>20000){r.ok=false;r.message="Notes exceed 20000 bytes.";return r;}r.person.notes=value;}
    else {r.ok=false;r.message="Editable fields: name, email, notes.";return r;}
    r.person.updatedUtc=nowUtc();
    const auto directory=personDirectoryPath(root,id);
    if(directory.empty()){r.ok=false;r.message="Person directory not found.";return r;}
    std::string error;if(!save(directory/"profile.meta.txt",r.person,error)){r.ok=false;r.message=error;return r;}
    if(!refreshPersonDossier(root,id,error)){r.ok=true;r.message="Person metadata was saved, but profile.txt refresh failed: "+error;return r;}
    r.ok=true;r.message="Person record and profile dossier updated.";return r;
}
std::vector<PersonRecord> listPeople(const fs::path& root,std::string& error) {
    std::vector<PersonRecord> result;error.clear();std::error_code ec;
    if(!fs::exists(root,ec))return result;
    std::size_t invalidProfiles=0;
    for(fs::directory_iterator it(root,fs::directory_options::skip_permission_denied,ec),end;it!=end&&!ec;it.increment(ec)){
        if(!it->is_directory(ec)||ec){ec.clear();continue;}
        auto loaded=loadPersonDirectory(it->path());
        const auto directoryName=it->path().filename().string();
        const bool directoryMatches=loaded.ok &&
            (directoryName==loaded.person.id ||
             (directoryName.size()>loaded.person.id.size()+2 &&
              directoryName.compare(directoryName.size()-loaded.person.id.size(),loaded.person.id.size(),loaded.person.id)==0 &&
              directoryName[directoryName.size()-loaded.person.id.size()-1]=='-' &&
              directoryName[directoryName.size()-loaded.person.id.size()-2]=='-'));
        if(!loaded.ok||!validId(loaded.person.id)||!directoryMatches){++invalidProfiles;continue;}
        result.push_back(std::move(loaded.person));
    }
    if(invalidProfiles)error="Skipped "+std::to_string(invalidProfiles)+" invalid, corrupt or ID-mismatched profile(s).";
    if(ec){if(!error.empty())error+=" ";error+="Directory enumeration error: "+ec.message();}
    std::sort(result.begin(),result.end(),[](const auto&a,const auto&b){return a.id<b.id;});
    return result;
}
fs::path personDirectoryPath(const fs::path& root,const std::string& personId) {
    if(!validId(personId)) return {};
    std::error_code ec;
    if(!fs::is_directory(root,ec)||ec) return {};
    fs::path match;
    for(fs::directory_iterator it(root,fs::directory_options::skip_permission_denied,ec),end;it!=end&&!ec;it.increment(ec)) {
        if(!it->is_directory(ec)||ec){ec.clear();continue;}
        auto loaded=loadPersonDirectory(it->path());
        if(!loaded.ok||loaded.person.id!=personId) continue;
        const auto directoryName=it->path().filename().string();
        const bool directoryMatches=directoryName==personId ||
            (directoryName.size()>personId.size()+2 &&
             directoryName.compare(directoryName.size()-personId.size(),personId.size(),personId)==0 &&
             directoryName[directoryName.size()-personId.size()-1]=='-' &&
             directoryName[directoryName.size()-personId.size()-2]=='-');
        if(!directoryMatches||!match.empty()) return {};
        match=it->path();
    }
    return match;
}
std::vector<PersonRecord> searchPeople(const fs::path& root,const std::string& query,std::string& error) {
    auto all=listPeople(root,error);std::vector<PersonRecord> found;const auto q=lower(query);
    if(q.empty())return found;
    for(auto& p:all) if(lower(p.id+" "+p.name+" "+p.email+" "+p.notes).find(q)!=std::string::npos)found.push_back(std::move(p));
    return found;
}
}
