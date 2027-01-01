#include "rdlit/config.hpp"
#include "rdlit/storage.hpp"
#include "rdlit/contacts.hpp"
#include "rdlit/dossier.hpp"
#include "rdlit/data_txt.hpp"
#include "rdlit/raw_input.hpp"
#include "rdlit/ai.hpp"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <chrono>
#include <charconv>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <string>
#include <utility>
#include <string_view>
#include <system_error>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <conio.h>
#endif
namespace fs=std::filesystem;
namespace {
constexpr std::string_view kVersion="0.6.1";
constexpr std::string_view kProduct="RAW DATA LOCAL INTELLIGENCE TERMINAL";

enum class Tone { primary, accent, success, warning, error, muted, info };

class TerminalTheme {
public:
    TerminalTheme() noexcept {
#ifdef _WIN32
        output_ = GetStdHandle(STD_OUTPUT_HANDLE);
        if (output_ == INVALID_HANDLE_VALUE || output_ == nullptr) return;
        if (!GetConsoleMode(output_, &previousMode_)) return;
        const DWORD requested = previousMode_ | ENABLE_VIRTUAL_TERMINAL_PROCESSING;
        enabled_ = SetConsoleMode(output_, requested) != 0;
#else
        enabled_ = false;
#endif
    }

    ~TerminalTheme() {
#ifdef _WIN32
        if (enabled_ && output_ != nullptr && output_ != INVALID_HANDLE_VALUE) {
            SetConsoleMode(output_, previousMode_);
        }
#endif
    }

    TerminalTheme(const TerminalTheme&) = delete;
    TerminalTheme& operator=(const TerminalTheme&) = delete;

    std::string paint(Tone tone, std::string_view text) const {
        if (!enabled_) return std::string(text);
        return std::string(code(tone)) + std::string(text) + "\x1b[0m";
    }

    const char* code(Tone tone) const noexcept {
        if (!enabled_) return "";
        switch (tone) {
        case Tone::primary: return "\x1b[92m";
        case Tone::accent:  return "\x1b[97m";
        case Tone::success: return "\x1b[32m";
        case Tone::warning: return "\x1b[93m";
        case Tone::error:   return "\x1b[91m";
        case Tone::muted:   return "\x1b[90m";
        case Tone::info:    return "\x1b[94m";
        }
        return "";
    }

private:
#ifdef _WIN32
    HANDLE output_ = nullptr;
    DWORD previousMode_ = 0;
#endif
    bool enabled_ = false;
};

TerminalTheme g_terminal;

struct RuntimePaths {
    fs::path root,configFile,models,logs;
    rdlit::StorageLayout storage;
    rdlit::StorageResult storageState;
    bool aiEnabled = false;
    std::string aiBackend = "disabled";
    std::string aiModel = "rdlit-extractor:0.1.7";
    std::string assistantModel = "qwen3:4b-instruct-2507-q4_K_M";
};
std::string trim(std::string value) {
    auto first=std::find_if_not(value.begin(),value.end(),[](unsigned char c){return std::isspace(c)!=0;});
    if(first==value.end())return {};
    auto last=std::find_if_not(value.rbegin(),value.rend(),[](unsigned char c){return std::isspace(c)!=0;}).base();
    return {first,last};
}
std::string lower(std::string value) {
    std::transform(value.begin(),value.end(),value.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
    return value;
}
fs::path pathFromUtf8(const std::string& value) {
    std::u8string encoded;encoded.reserve(value.size());
    for(unsigned char c:value)encoded.push_back(static_cast<char8_t>(c));
    return fs::path(encoded);
}
std::string pathToUtf8(const fs::path& path) {
    const auto text=path.u8string();return {reinterpret_cast<const char*>(text.data()),text.size()};
}
std::vector<std::string> tokenize(const std::string& input,bool& valid) {
    std::vector<std::string> args;std::string current;bool quoted=false,started=false,escape=false;char quote=0;valid=true;
    for(char c:input) {
        if(escape){current.push_back(c);escape=false;started=true;continue;}
        if(quoted&&c=='\\'){escape=true;continue;}
        if(quoted){if(c==quote)quoted=false;else current.push_back(c);continue;}
        if(c=='"'){quoted=true;quote=c;started=true;continue;}
        if(std::isspace(static_cast<unsigned char>(c))) {
            if(started){args.push_back(current);current.clear();started=false;}
        } else {current.push_back(c);started=true;}
    }
    if(quoted||escape){valid=false;return {};}
    if(started)args.push_back(current);
    return args;
}
void printBanner() {
    const std::string logo =
        "  RRRR   DDDD   L      III  TTTTT\n"
        "  R   R  D   D  L       I     T\n"
        "  RRRR   D   D  L       I     T\n"
        "  R  R   D   D  L       I     T\n"
        "  R   R  DDDD   LLLLL  III    T\n";
    std::cout << "\n" << g_terminal.paint(Tone::primary, logo) << "\n"
              << "  " << g_terminal.paint(Tone::accent, kProduct) << "\n"
              << "  " << g_terminal.paint(Tone::muted,
                    "Version " + std::string(kVersion) + " | LOCAL FILESYSTEM WORKSPACE") << "\n"
              << "  " << g_terminal.paint(Tone::muted,
                    "------------------------------------------------------------") << "\n";
}
void printHelp() {
    std::cout<<"\n"<<g_terminal.paint(Tone::accent,"RAW INPUT — PRIMARY WORKFLOW")<<"\n"
      <<"  <text>                        Save this line immediately as raw input\n"
      <<"  :capture                      Start multiline capture; finish with :end\n"
      <<"  :capture --context \"...\"    Add separate user context to multiline input\n"
      <<"  :input list                   List captured inputs\n"
      <<"  :input show <ID>              Verify and display an input\n"
      <<"  :input verify <ID>            Verify original and context hashes\n"
      <<"  ::text                        Store a literal line beginning with ':'\n"
      <<"  Inside capture, ::end stores the literal text ':end'; :cancel discards.\n"
      <<"\n"<<g_terminal.paint(Tone::accent,"SYSTEM COMMANDS")<<"\n"
      <<"  :help                         Show commands\n  :status                       Runtime and data status\n"
      <<"  :storage                      Show storage location\n  :storage set <path>           Change storage location\n"
      <<"  :scan                         Inventory Raw Data files\n"
      <<"  :model                        Local AI configuration\n"
      <<"  :ask <question>               Ask the local RDLIT assistant\n"
      <<"  :delivery <ve> <va> <vr> <de> <da> <dr>  Print edit summary\n"
      <<"  :review list                  List AI items requiring review\n"
      <<"  :review show <INPUT-ID>       Inspect reasons and verify source evidence\n"
      <<"  :clear                        Clear terminal\n  :quit                         Exit\n"
      <<"\n"<<g_terminal.paint(Tone::accent,"PERSON RECORDS")<<"\n"
      <<"  :person add \"name\" \"email\" \"notes\"\n"
      <<"  :person list\n  :person show <ID>\n  :person search \"query\"\n"
      <<"  :person edit <ID> <name|email|notes> \"new value\"\n"
      <<"\nRaw input is committed first; local AI then proposes evidence-backed facts.\n\n";
}
void showStorage(const RuntimePaths& p) {
    std::cout<<"\n"<<g_terminal.paint(Tone::accent,"FILESYSTEM STORAGE")<<"\n  State          : "
      <<g_terminal.paint(p.storageState.ok?Tone::success:Tone::error,p.storageState.ok?"READY":"UNAVAILABLE")
      <<"\n  Root           : "<<pathToUtf8(p.storage.root)<<"\n  Personas       : "<<pathToUtf8(p.storage.persons)
      <<"\n  Organizaciones : "<<pathToUtf8(p.storage.organizations)<<"\n  Raw Data       : "<<pathToUtf8(p.storage.rawData)
      <<"\n  Raw Inbox     : "<<pathToUtf8(p.storage.rawInbox)
      <<"\n  Sin clasificar : "<<pathToUtf8(p.storage.unclassified)<<"\n  Registro       : "<<pathToUtf8(p.storage.registry)
      <<"\n  Result         : "<<p.storageState.message<<"\n\n";
}
void showStatus(const RuntimePaths& p) {
    std::string error;const auto people=rdlit::listPeople(p.storage.persons,error);
    const bool aiReady = p.aiEnabled && p.aiBackend == "ollama" && rdlit::isLocalOllamaAvailable(p.aiModel);
    const bool assistantReady = p.aiEnabled && p.aiBackend == "ollama" && rdlit::isLocalOllamaAvailable(p.assistantModel);
    std::cout<<"\n"<<g_terminal.paint(Tone::accent,"RUNTIME STATUS")<<"\n  Application  : RDLIT "<<kVersion<<"\n  Install root : "<<pathToUtf8(p.root)
      <<"\n  Storage      : "<<g_terminal.paint(p.storageState.ok?Tone::success:Tone::error,p.storageState.ok?"READY":"UNAVAILABLE")<<"\n  Data root    : "<<pathToUtf8(p.storage.root)
      <<"\n  People       : "<<people.size()<<"\n  Raw inputs   : "<<rdlit::countRawInputs(p.storage.rawInbox)
      <<"\n  Raw files    : "<<rdlit::countFiles(p.storage.rawData)
      <<"\n  Extraction AI: "<<g_terminal.paint(aiReady?Tone::success:Tone::warning,aiReady?"READY":"NOT CONNECTED")<<" ("<<p.aiModel<<")"
      <<"\n  Assistant    : "<<g_terminal.paint(assistantReady?Tone::success:Tone::warning,assistantReady?"READY":"NOT CONNECTED")<<" ("<<p.assistantModel<<")"
      <<"\n  Network      : "<<g_terminal.paint(Tone::muted,"NO NETWORK CLIENT")
      <<"\n  Database     : "<<g_terminal.paint(Tone::muted,"NONE (FILESYSTEM RECORDS)")<<"\n";
    if(!error.empty())std::cout<<"  Record warning: "<<error<<"\n";
    if(!p.storageState.ok)std::cout<<"  Storage detail: "<<p.storageState.message<<"\n";
    std::cout<<"\n";
}
void scanRawData(const RuntimePaths& p) {
    std::error_code ec;
    if(!fs::is_directory(p.storage.rawData,ec)||ec){std::cout<<"\n"<<g_terminal.paint(Tone::error,"[ERROR]")<<" Raw Data folder unavailable.\n\n";return;}
    std::vector<fs::path> files;
    fs::recursive_directory_iterator it(p.storage.rawData,fs::directory_options::skip_permission_denied,ec),end;
    while(it!=end){if(ec){ec.clear();it.increment(ec);continue;}if(it->is_regular_file(ec)&&!ec)files.push_back(it->path());ec.clear();it.increment(ec);}
    std::sort(files.begin(),files.end());
    std::cout<<"\n"<<g_terminal.paint(Tone::accent,"RAW DATA INVENTORY")<<"\n  Files: "<<files.size()<<"\n";
    for(const auto& f:files){std::error_code se;auto n=fs::file_size(f,se);std::cout<<"  "<<g_terminal.paint(Tone::accent,"[FILE]")<<" "<<pathToUtf8(f.lexically_relative(p.storage.rawData));if(!se)std::cout<<g_terminal.paint(Tone::muted," ("+std::to_string(n)+" bytes)");std::cout<<"\n";}
    if(files.empty())std::cout<<"  No files found.\n";
    std::cout<<"\n"<<g_terminal.paint(Tone::info,"[INFO] Inventory only. File contents were not opened.")<<"\n\n";
}
void showModel(const RuntimePaths& p) {
    const bool ready = p.aiEnabled && p.aiBackend == "ollama" &&
        rdlit::isLocalOllamaAvailable(p.aiModel);
    const bool assistantReady = p.aiEnabled && p.aiBackend == "ollama" &&
        rdlit::isLocalOllamaAvailable(p.assistantModel);
    std::cout<<"\n"<<g_terminal.paint(Tone::accent,"LOCAL MODEL CONFIGURATION")
      <<"\n  Config       : "<<pathToUtf8(p.configFile)
      <<"\n  Backend      : "<<p.aiBackend
      <<"\n  Extraction   : "<<p.aiModel
      <<"\n  Assistant    : "<<p.assistantModel
      <<"\n  Endpoint     : 127.0.0.1:11434 (loopback only)"
      <<"\n  Extractor    : "<<g_terminal.paint(ready?Tone::success:Tone::warning,ready?"READY":"NOT AVAILABLE")
      <<"\n  Assistant    : "<<g_terminal.paint(assistantReady?Tone::success:Tone::warning,assistantReady?"READY":"NOT AVAILABLE")
      <<"\n  Enabled      : "<<(p.aiEnabled?"yes":"no")
      <<"\n  Remote API   : disabled"
      <<"\n  Network      : disabled by design"
      <<"\n\nExtraction and conversation use separate local models and prompts. Workspace questions are read-only; raw text is saved before extraction.\n\n";
}
std::string buildRdlitWorkspaceContext(const RuntimePaths& p) {
    constexpr std::size_t contextLimit = 16000;
    std::string context;
    context.reserve(contextLimit);
    const auto append = [&](const std::string& value) {
        if (context.size() >= contextLimit) return;
        const std::size_t remaining = contextLimit - context.size();
        context.append(value, 0, std::min(value.size(), remaining));
    };

    append("WORKSPACE SUMMARY\n");
    append("Storage: " + std::string(p.storageState.ok ? "READY" : "UNAVAILABLE") + "\n");
    if (!p.storageState.ok) append("Storage detail: " + p.storageState.message + "\n");

    std::string peopleError;
    auto people = rdlit::listPeople(p.storage.persons, peopleError);
    std::stable_sort(people.begin(), people.end(),
        [](const auto& left, const auto& right) {
            return left.updatedUtc > right.updatedUtc;
        });
    append("Contact count: " + std::to_string(people.size()) + "\n");
    append("CONTACT PROFILES (up to 24 most recently updated)\n");
    std::size_t peopleIncluded = 0;
    for (const auto& person : people) {
        if (peopleIncluded >= 24 || context.size() >= 9000) break;
        std::string block = "[Contact: " + person.id + "]\n"
            "Name: " + person.name + "\n"
            "Email: " + person.email + "\n"
            "Notes: " + person.notes + "\n"
            "Updated UTC: " + person.updatedUtc + "\n";
        const fs::path directory = rdlit::personDirectoryPath(p.storage.persons, person.id);
        std::ifstream dossier(directory / "dossier.txt", std::ios::binary);
        if (dossier) {
            std::string content((std::istreambuf_iterator<char>(dossier)),
                std::istreambuf_iterator<char>());
            if (dossier.bad()) content.clear();
            if (content.size() > 600) content.resize(600);
            if (!content.empty()) block += "Dossier:\n" + content + "\n";
        }
        block += "\n";
        append(block);
        ++peopleIncluded;
    }
    if (!peopleError.empty()) append("Contact data warning: " + peopleError + "\n");

    std::string inputError;
    const auto inputs = rdlit::listRawInputs(p.storage.rawInbox, inputError);
    append("Raw input count: " + std::to_string(inputs.size()) + "\n");
    append("LATEST RAW INPUTS (up to 8; integrity checked before inclusion)\n");
    std::size_t inputsIncluded = 0;
    for (const auto& record : inputs) {
        if (inputsIncluded >= 8 || context.size() >= contextLimit) break;
        const auto verified = rdlit::readRawInput(p.storage.rawInbox, record.id);
        if (!verified.ok) {
            append("[Raw input: " + record.id + "] NOT INCLUDED: " + verified.message + "\n");
            continue;
        }
        std::string original = verified.originalText;
        std::string userContext = verified.contextText;
        if (original.size() > 900) original.resize(900);
        if (userContext.size() > 300) userContext.resize(300);
        std::string block = "[Raw input: " + verified.record.id + "]\n"
            "Received UTC: " + verified.record.receivedUtc + "\n"
            "State: " + verified.record.processingState + "\n"
            "Kind: " + verified.record.kind + "\n"
            "Verified source text (may be truncated):\n" + original + "\n";
        if (!userContext.empty()) block += "Separate user context:\n" + userContext + "\n";
        block += "\n";
        append(block);
        ++inputsIncluded;
    }
    if (peopleIncluded == 0 && inputsIncluded == 0)
        append("No contact profiles or readable raw inputs are currently available.\n");
    append("\nOnly the records included above are available to answer workspace-specific questions.");
    return context;
}

void reportCapture(const rdlit::RawInputResult& result, const RuntimePaths& p) {
    if (!result.ok) {
        std::cout<<"\n"<<g_terminal.paint(Tone::error,"[CAPTURE FAILED]")<<" "<<result.message<<"\n"
                 <<g_terminal.paint(Tone::warning,"The input was not confirmed as stored. No analysis was started.")<<"\n\n";
        return;
    }

    std::cout<<"\n"<<g_terminal.paint(Tone::success,"[CAPTURED]")<<" "<<result.record.id
             <<" | "<<result.record.originalBytes<<" bytes"
             <<" | SHA-256 "<<result.record.originalSha256<<"\n"
             <<g_terminal.paint(Tone::primary,"[PERSISTED]")<<" Sanitized copy committed and SHA-256 verified.\n";
    if (result.record.redactionCount > 0) {
        std::cout<<g_terminal.paint(Tone::warning,"[PRIVACY REDACTION] ")
                 <<result.record.redactionCount<<" sensitive value(s) removed before disk write"
                 <<" | categories: "<<result.record.redactionCategories<<"\\n";
    }

    if (!p.aiEnabled || p.aiBackend != "ollama") {
        std::cout<<g_terminal.paint(Tone::muted,"[AI DISABLED]")<<" Stored text remains pending; no AI analysis was started.\n\n";
        return;
    }

    std::string stateError;
    if (!rdlit::updateRawInputProcessingState(
            p.storage.rawInbox, result.record.id, "processing", stateError)) {
        std::cout<<g_terminal.paint(Tone::error,"[AI NOT STARTED]")<<" "<<stateError<<"\n\n";
        return;
    }

    // Always re-read and hash-verify the committed original before inference.
    const auto verified = rdlit::readRawInput(p.storage.rawInbox, result.record.id);
    if (!verified.ok) {
        rdlit::updateRawInputProcessingState(
            p.storage.rawInbox, result.record.id, "failed", stateError);
        std::cout<<g_terminal.paint(Tone::error,"[INTEGRITY ERROR]")<<" "<<verified.message
                 <<"\nOriginal remains stored; AI changes were not applied.\n\n";
        return;
    }

    const auto extraction = rdlit::extractFactsWithLocalModel(
        verified.originalText, p.aiModel);
    if (!extraction.ok) {
        rdlit::updateRawInputProcessingState(
            p.storage.rawInbox, result.record.id, "failed", stateError);
        std::cout<<g_terminal.paint(Tone::warning,"[AI FAILED]")<<" "<<extraction.message
                 <<"\nOriginal remains safely stored; no profile was changed.\n\n";
        return;
    }

    const auto applied = rdlit::applyVerifiedFacts(
        p.storage.persons,
        p.storage.registry / "AI Review",
        result.record.id,
        verified.record.originalSha256,
        extraction);

    if (!applied.ok) {
        rdlit::updateRawInputProcessingState(
            p.storage.rawInbox, result.record.id, "failed", stateError);
        std::cout<<g_terminal.paint(Tone::error,"[AI APPLY FAILED]")
                 <<"\nOriginal remains safely stored. No success is being reported.\n\n";
        for (const auto& message : applied.messages) std::cout<<"  "<<message<<"\n";
        return;
    }

    const std::string finalState = applied.needsReview ? "needs_review" : "completed";
    if (!rdlit::updateRawInputProcessingState(
            p.storage.rawInbox, result.record.id, finalState, stateError)) {
        std::cout<<g_terminal.paint(Tone::warning,"[STATE WARNING]")
                 <<" Facts were processed, but the raw manifest state could not be updated: "
                 <<stateError<<"\n";
    }

    std::cout<<g_terminal.paint(Tone::success,"[AI PROCESSED]")
             <<" Model: "<<p.aiModel
             <<" | facts added: "<<applied.factsAdded
             <<" | unchanged: "<<applied.factsUnchanged
             <<" | profiles created: "<<applied.profilesCreated
             <<" | state: "<<finalState<<"\n";
    for (const auto& message : applied.messages) std::cout<<"  "<<message<<"\n";
    if (!extraction.review.empty()) {
        for (const auto& item : extraction.review) {
            std::cout<<g_terminal.paint(Tone::warning,"  [REVIEW] ")
                     <<item.reason;
            if (!item.evidence.empty()) std::cout<<" | evidence: "<<item.evidence;
            std::cout<<"\n";
        }
    }
    std::cout<<"\n";
}
void beginRawCapture(const std::string& command,const RuntimePaths& p) {
    if(!p.storageState.ok) {
        std::cout<<"\n"<<g_terminal.paint(Tone::error,"[ERROR]")<<" Storage is unavailable: "<<p.storageState.message<<"\n\n";
        return;
    }
    bool valid=false;
    const auto args=tokenize(command,valid);
    std::string context;
    if(!valid || args.empty() || lower(args[0])!=":capture" ||
       (args.size()!=1 && !(args.size()==3 && lower(args[1])=="--context"))) {
        std::cout<<"\n"<<g_terminal.paint(Tone::error,"[ERROR]")<<" Syntax: :capture [--context \"user context\"]\n\n";
        return;
    }
    if(args.size()==3) context=args[2];

    std::cout<<"\n"<<g_terminal.paint(Tone::accent,"RAW INPUT CAPTURE")<<"\n"
             <<g_terminal.paint(Tone::muted,"Enter the content below. A line containing only :end commits it.")<<"\n"
             <<g_terminal.paint(Tone::muted,"Use ::end to include the literal line :end. Type :cancel to discard.")<<"\n"
             <<g_terminal.paint(Tone::info,"No classification or analysis is required before saving.")<<"\n\n";
    std::string original;
    std::string line;
    bool hasLine=false;
    bool finished=false;
    while(std::getline(std::cin,line)) {
        if(line==":end") { finished=true; break; }
        if(line==":cancel") {
            std::cout<<"\n[CANCELLED] No input was stored.\n\n";
            return;
        }
        if(line=="::end") line=":end";
        else if(line=="::cancel") line=":cancel";
        if(hasLine) original.push_back('\n');
        original += line;
        hasLine=true;
    }
    if(!finished) {
        std::cout<<"\n[CAPTURE INTERRUPTED] Input stream closed before :end. Nothing was committed.\n\n";
        return;
    }
    const auto result=rdlit::captureRawText(p.storage.rawInbox,original,context);
    reportCapture(result, p);
}
void handleRawInput(const std::string& command,const RuntimePaths& p) {
    bool valid=false;
    const auto args=tokenize(command,valid);
    if(!valid || args.size()<2 || lower(args[0])!=":input") {
        std::cout<<"\n"<<g_terminal.paint(Tone::error,"[ERROR]")<<" Syntax: :input list | show <ID> | verify <ID>\n\n";
        return;
    }
    const auto action=lower(args[1]);
    if(action=="list" && args.size()==2) {
        std::string error;
        const auto records=rdlit::listRawInputs(p.storage.rawInbox,error);
        std::cout<<"\n"<<g_terminal.paint(Tone::accent,"RAW INPUTS")<<" ("<<records.size()<<")\n";
        for(const auto& record:records) {
            std::cout<<"  "<<record.id<<" | "<<record.receivedUtc
                     <<" | "<<record.originalBytes<<" bytes"
                     <<" | "<<record.kind
                     <<" | "<<(record.contextFile.empty()?"no context":"context")
                     <<" | redactions: "<<record.redactionCount
                     <<" | "<<record.processingState<<"\n";
        }
        if(!error.empty()) std::cout<<"[WARNING] "<<error<<"\n";
        if(records.empty() && error.empty()) std::cout<<"  No captured inputs.\n";
        std::cout<<"Metadata listing does not re-hash payloads; use :input verify <ID>.\n\n";
        return;
    }
    if((action=="show" || action=="verify") && args.size()==3) {
        const auto result=rdlit::readRawInput(p.storage.rawInbox,args[2]);
        if(!result.ok) {
            std::cout<<"\n[INTEGRITY ERROR] "<<result.message<<"\n\n";
            return;
        }
        if(action=="verify") {
            std::cout<<"\n"<<g_terminal.paint(Tone::success,"[VERIFIED]")<<" "<<result.record.id
                     <<" | stored text and optional context match their SHA-256 manifests.\n\n";
            return;
        }
        std::cout<<"\n"<<g_terminal.paint(Tone::accent,"RAW INPUT")<<" "<<result.record.id
                 <<"\nReceived (UTC): "<<result.record.receivedUtc
                 <<"\nBytes: "<<result.record.originalBytes
                 <<"\nSHA-256: "<<result.record.originalSha256
                 <<"\nIntegrity: VERIFIED\n\n--- STORED TEXT (SENSITIVE VALUES REDACTED IF DETECTED) ---\n";
        if (result.record.redactionCount > 0) {
            std::cout<<"[PRIVACY REDACTION] "<<result.record.redactionCount
                     <<" value(s) removed | categories: "<<result.record.redactionCategories<<"\\n";
        }
        std::cout<<result.originalText;
        if(result.originalText.empty() || result.originalText.back()!='\n') std::cout<<'\n';
        if(!result.contextText.empty()) {
            std::cout<<"\n--- USER CONTEXT (SEPARATE) ---\n";
            std::cout<<result.contextText;
            if(result.contextText.back()!='\n') std::cout<<'\n';
        }
        std::cout<<"\n";
        return;
    }
    std::cout<<"\n"<<g_terminal.paint(Tone::error,"[ERROR]")<<" Syntax: :input list | show <ID> | verify <ID>\n\n";
}
bool decodeHex(const std::string& encoded, std::string& decoded) {
    if (encoded.size() % 2 != 0) return false;
    auto nibble = [](unsigned char ch) -> int {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
        if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
        return -1;
    };
    decoded.clear();
    decoded.reserve(encoded.size() / 2);
    for (std::size_t i = 0; i < encoded.size(); i += 2) {
        const int high = nibble(static_cast<unsigned char>(encoded[i]));
        const int low = nibble(static_cast<unsigned char>(encoded[i + 1]));
        if (high < 0 || low < 0) return false;
        decoded.push_back(static_cast<char>((high << 4) | low));
    }
    return true;
}

bool readStoredFact(
    const fs::path& file,
    std::string& value,
    std::string& evidence) {
    std::ifstream input(file, std::ios::binary);
    if (!input) return false;
    std::string line;
    if (!std::getline(input, line) || line != "RDLIT_FACT_V1") return false;
    bool hasValue = false;
    std::string evidenceHex;
    while (std::getline(input, line)) {
        if (line.rfind("value=", 0) == 0) {
            value = line.substr(6);
            hasValue = true;
        } else if (line.rfind("evidence_hex=", 0) == 0) {
            evidenceHex = line.substr(13);
        } else if (line.rfind("evidence=", 0) == 0) {
            evidence = line.substr(9); // Backward compatibility with 0.4.0 development files.
        }
    }
    if (!evidenceHex.empty()) {
        std::string decoded;
        if (!decodeHex(evidenceHex, decoded)) return false;
        evidence = std::move(decoded);
    }
    return hasValue && !value.empty();
}

void handleReview(const std::string& command, const RuntimePaths& p) {
    bool valid = false;
    const auto args = tokenize(command, valid);
    if (!valid || args.size() < 2 || lower(args[0]) != ":review") {
        std::cout << "\n[ERROR] Syntax: :review list | show <INPUT-ID>\n\n";
        return;
    }

    const fs::path reviewRoot = p.storage.registry / "AI Review";
    std::error_code ec;
    const std::string action = lower(args[1]);

    if (action == "list" && args.size() == 2) {
        if (!fs::is_directory(reviewRoot, ec) || ec) {
            std::cout << "\n" << g_terminal.paint(Tone::accent, "AI REVIEW QUEUE")
                      << "\n  No review items.\n\n";
            return;
        }

        std::vector<fs::path> files;
        for (fs::directory_iterator it(reviewRoot, ec), end; it != end && !ec; it.increment(ec)) {
            if (it->is_regular_file(ec) && !ec && it->path().extension() == ".txt") {
                files.push_back(it->path());
            }
            ec.clear();
        }
        std::sort(files.begin(), files.end());

        std::cout << "\n" << g_terminal.paint(Tone::accent, "AI REVIEW QUEUE")
                  << " (" << files.size() << ")\n";
        for (const auto& file : files) {
            std::ifstream input(file, std::ios::binary);
            std::string line;
            std::string rawId;
            std::string sourceHash;
            while (std::getline(input, line)) {
                if (line.rfind("raw_input_id=", 0) == 0) rawId = line.substr(13);
                else if (line.rfind("source_sha256=", 0) == 0) sourceHash = line.substr(14);
            }
            std::cout << "  " << (rawId.empty() ? file.stem().string() : rawId)
                      << " | " << (sourceHash.empty() ? "source hash missing" : sourceHash.substr(0, 12))
                      << "\n";
        }
        if (ec) std::cout << "[WARNING] Review directory enumeration was incomplete: " << ec.message() << "\n";
        if (files.empty() && !ec) std::cout << "  No review items.\n";
        std::cout << "\nUse :review show <INPUT-ID> to inspect an item.\n\n";
        return;
    }

    if (action == "show" && args.size() == 3) {
        const std::string rawId = args[2];
        const bool validId =
            rawId.size() >= 7 && rawId.size() <= 100 && rawId.rfind("I-", 0) == 0 &&
            std::all_of(rawId.begin() + 2, rawId.end(),
                [](unsigned char ch) { return (ch >= '0' && ch <= '9') || ch == '-'; });
        if (!validId) {
            std::cout << "\n[ERROR] Invalid input ID.\n\n";
            return;
        }

        const fs::path reviewFile = reviewRoot / (rawId + ".txt");
        std::ifstream input(reviewFile, std::ios::binary);
        if (!input) {
            std::cout << "\n[ERROR] No review item exists for " << rawId << ".\n\n";
            return;
        }

        struct ReviewDetail {
            std::string reason;
            std::string evidence;
        };
        std::vector<ReviewDetail> details;
        std::string sourceHash;
        std::string line;
        bool validHeader = false;
        while (std::getline(input, line)) {
            if (line == "RDLIT_AI_REVIEW_V1") validHeader = true;
            else if (line.rfind("source_sha256=", 0) == 0) sourceHash = line.substr(14);
            else if (line.rfind("reason=", 0) == 0) details.push_back({line.substr(7), {}});
            else if (line.rfind("evidence_hex=", 0) == 0 && !details.empty()) {
                std::string evidence;
                if (decodeHex(line.substr(13), evidence)) details.back().evidence = std::move(evidence);
            } else if (line.rfind("application_note=", 0) == 0) {
                details.push_back({"Application: " + line.substr(17), {}});
            }
        }

        if (!validHeader) {
            std::cout << "\n[ERROR] Review record has an unsupported format.\n\n";
            return;
        }

        const auto raw = rdlit::readRawInput(p.storage.rawInbox, rawId);
        const bool sourceVerified = raw.ok && raw.record.originalSha256 == sourceHash;
        std::cout << "\n" << g_terminal.paint(Tone::accent, "AI REVIEW ITEM")
                  << " " << rawId
                  << "\n  Source integrity: "
                  << g_terminal.paint(sourceVerified ? Tone::success : Tone::error,
                      sourceVerified ? "VERIFIED" : "NOT VERIFIED")
                  << "\n  Source SHA-256: " << sourceHash << "\n";

        if (!raw.ok) std::cout << "  Source error: " << raw.message << "\n";
        else if (raw.record.originalSha256 != sourceHash) {
            std::cout << "  [WARNING] Review record hash does not match the stored original.\n";
        }

        for (std::size_t i = 0; i < details.size(); ++i) {
            std::cout << "\n  [" << (i + 1) << "] " << details[i].reason << "\n";
            if (!details[i].evidence.empty()) {
                const bool evidenceVerified = raw.ok &&
                    raw.originalText.find(details[i].evidence) != std::string::npos;
                std::cout << "      Evidence: " << details[i].evidence << "\n"
                          << "      Match: "
                          << g_terminal.paint(evidenceVerified ? Tone::success : Tone::error,
                              evidenceVerified ? "EXACT SOURCE SUBSTRING" : "NOT VERIFIED")
                          << "\n";
            }
        }
        std::cout << "\nThe review item is read-only. No contact data was changed.\n\n";
        return;
    }

    std::cout << "\n[ERROR] Syntax: :review list | show <INPUT-ID>\n\n";
}

void printPerson(const rdlit::PersonRecord& person, const fs::path& personsRoot) {
    const fs::path directory = rdlit::personDirectoryPath(personsRoot, person.id);
    std::ifstream dossier(directory / "dossier.txt", std::ios::binary);
    std::cout << "\n" << g_terminal.paint(Tone::accent, "PERSON DOSSIER") << "\n";
    if (!dossier) {
        std::cout << "  Full Name: " << person.name << "\n\n";
        return;
    }

    std::string line;
    bool hasContent = false;
    while (std::getline(dossier, line)) {
        line = trim(std::move(line));
        if (line.empty()) continue;
        std::cout << "  " << line << "\n";
        hasContent = true;
    }
    if (!hasContent) std::cout << "  Full Name: " << person.name << "\n";
    if (dossier.bad()) std::cout << "  [WARNING] Dossier read was incomplete.\n";
    std::cout << "\n";
}
void handlePerson(const std::string& input,const RuntimePaths& p) {
    bool valid=false;auto a=tokenize(input,valid);
    if(!valid||a.size()<2||lower(a[0])!=":person"){std::cout<<"\n"<<g_terminal.paint(Tone::error,"[ERROR]")<<" Invalid syntax. Use :help.\n\n";return;}
    const auto action=lower(a[1]);rdlit::RecordResult r;
    if(action=="add"&&a.size()==5) {
        r=rdlit::createPerson(p.storage.persons,a[2],a[3],a[4]);
        if(r.ok){std::cout<<"\n[OK] "<<r.message<<"\n";printPerson(r.person,p.storage.persons);}else std::cout<<"\n[ERROR] "<<r.message<<"\n\n";
    } else if(action=="list"&&a.size()==2) {
        std::string error;auto people=rdlit::listPeople(p.storage.persons,error);
        std::cout<<"\nPEOPLE ("<<people.size()<<")\n";
        for(const auto& person:people)std::cout<<"  "<<person.name<<" | "<<person.email<<" | "<<person.id<<"\n";
        if(!error.empty())std::cout<<"[WARNING] "<<error<<"\n";
        if(people.empty())std::cout<<"  No valid records found.\n";
        std::cout<<"\n";
    } else if(action=="show"&&a.size()==3) {
        r=rdlit::readPerson(p.storage.persons,a[2]);if(r.ok)printPerson(r.person,p.storage.persons);else std::cout<<"\n[ERROR] "<<r.message<<"\n\n";
    } else if(action=="search"&&a.size()==3) {
        std::string error;auto found=rdlit::searchPeople(p.storage.persons,a[2],error);
        std::cout<<"\nSEARCH RESULTS ("<<found.size()<<")\n";
        for(const auto& person:found)std::cout<<"  "<<person.name<<" | "<<person.email<<" | "<<person.id<<"\n";
        if(!error.empty())std::cout<<"[WARNING] "<<error<<"\n";
        std::cout<<"\n";
    } else if(action=="edit"&&a.size()==5) {
        r=rdlit::updatePerson(p.storage.persons,a[2],lower(a[3]),a[4]);
        if(r.ok){std::cout<<"\n[OK] "<<r.message<<"\n";printPerson(r.person,p.storage.persons);}else std::cout<<"\n[ERROR] "<<r.message<<"\n\n";
    } else {
        std::cout<<"\n"<<g_terminal.paint(Tone::error,"[ERROR]")<<" Invalid person command. Use :help for syntax.\n\n";
    }
}
bool extractStoragePath(const std::string& input,std::string& output) {
    constexpr std::string_view prefix=":storage set";
    if(input.size()<prefix.size()||lower(input.substr(0,prefix.size()))!=prefix)return false;
    if(input.size()>prefix.size()&&!std::isspace(static_cast<unsigned char>(input[prefix.size()])))return false;
    output=trim(input.substr(prefix.size()));if(output.empty())return false;
    if(output.front()=='"'){ char q=output.front();if(output.size()<2||output.back()!=q)return false;output=output.substr(1,output.size()-2); }
    return !output.empty();
}
void changeStorage(RuntimePaths& p,const std::string& requested) {
    std::error_code ec;fs::path selected=pathFromUtf8(requested);if(selected.is_relative())selected=p.root/selected;
    selected=fs::absolute(selected,ec).lexically_normal();
    if(ec){std::cout<<"\n[ERROR] Cannot resolve path: "<<ec.message()<<"\n\n";return;}
    auto candidate=rdlit::makeStorageLayout(selected);auto result=rdlit::prepareStorage(candidate);
    if(!result.ok){std::cout<<"\n[ERROR] Storage change rejected: "<<result.message<<"\n\n";return;}
    if(!rdlit::saveStorageRoot(p.configFile,selected)){std::cout<<"\n[ERROR] Could not persist storage path. Active path unchanged.\n\n";return;}
    p.storage=candidate;p.storageState=result;
    std::cout<<"\n"<<g_terminal.paint(Tone::success,"[OK]")<<" Storage path changed to "<<pathToUtf8(selected)<<"\n"
      <<"Previous data was not moved, copied or deleted.\n\n";
}
bool selfTest(const RuntimePaths& p) {
    const bool dirs=fs::is_directory(p.storage.persons)&&fs::is_directory(p.storage.organizations)&&
      fs::is_directory(p.storage.rawData)&&fs::is_directory(p.storage.rawInbox)&&
      fs::is_directory(p.storage.unclassified)&&fs::is_directory(p.storage.registry);
    if(!p.storageState.ok||!dirs){std::cerr<<"FAIL: storage initialization\n";return false;}
    const auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
    const auto testRoot=fs::temp_directory_path()/("rdlit-selftest-"+std::to_string(stamp));
    std::error_code ec;fs::create_directories(testRoot,ec);if(ec){std::cerr<<"FAIL: test directory\n";return false;}
    bool ok=true;

    {
        const auto malformedConfig = testRoot / "config-malformed.toml";
        {
            std::ofstream out(malformedConfig, std::ios::binary);
            out << "[ai]\nmodel = \"broken\\\"\n";
        }
        const auto fallback = rdlit::loadConfig(malformedConfig, testRoot);
        if (fallback.aiModel != "rdlit-extractor:0.1.7") {
            std::cerr << "FAIL: malformed quoted config value was accepted or model fallback is stale\n";
            ok = false;
        }

        const auto validConfig = testRoot / "config-valid.toml";
        {
            std::ofstream out(validConfig, std::ios::binary);
            out << "[ai]\nmodel = \"test\\\"model\"\n";
        }
        const auto parsed = rdlit::loadConfig(validConfig, testRoot);
        if (parsed.aiModel != "test\"model") {
            std::cerr << "FAIL: escaped quote in valid config value was not parsed\n";
            ok = false;
        }
    }

    const auto slashDate = rdlit::findAmbiguousNumericBirthDates("Alexia nació el 04/05/2012");
    const auto dotDate = rdlit::findAmbiguousNumericBirthDates("Marta nació en 03.04.2011");
    const auto englishDate = rdlit::findAmbiguousNumericBirthDates("Birth date: 04-05-2012");
    const auto validIsoDate = rdlit::findAmbiguousNumericBirthDates("Alexia nació el 2012-10-24");
    const auto crossLineDate = rdlit::findAmbiguousNumericBirthDates("Alexia nació hace años.\n04/05/2012");
    if (slashDate.size() != 1 || dotDate.size() != 1 || englishDate.size() != 1 ||
        !validIsoDate.empty() || !crossLineDate.empty()) {
        std::cerr<<"FAIL: deterministic numeric birth-date preflight rules\n";
        ok=false;
    }

    {
        const auto fixtureDir=fs::temp_directory_path()/("rdlit-data-txt-selftest-"+std::to_string(stamp));
        fs::create_directories(fixtureDir,ec);
        const auto fixture=fixtureDir/"data.txt";
        const std::string before=
            "Nombre: Alexia Olivares\r\n"
            "Fecha Nacimiento: 24/10/2012\r\n"
            "Pais de origen: Ecuador\r\n"
            "IDENTIFICATION\r\n"
            "- Nombre: Contacto de emergencia\r\n"
            "- DNI: 00000000T\r\n"
            "WORK & EDUCATION\r\n"
            "- Profesión: analista de datos\r\n";
        { std::ofstream out(fixture,std::ios::binary); out.write(before.data(),static_cast<std::streamsize>(before.size())); }
        const auto patched=rdlit::patchDataTxtField(fixture,"Nombre","Alexia Elizabeth Olivares");
        const std::string expected=
            "Nombre: Alexia Elizabeth Olivares\r\n"
            "Fecha Nacimiento: 24/10/2012\r\n"
            "Pais de origen: Ecuador\r\n"
            "IDENTIFICATION\r\n"
            "- Nombre: Contacto de emergencia\r\n"
            "- DNI: 00000000T\r\n"
            "WORK & EDUCATION\r\n"
            "- Profesión: analista de datos\r\n";
        std::ifstream in(fixture,std::ios::binary);
        const std::string after((std::istreambuf_iterator<char>(in)),std::istreambuf_iterator<char>());
        in.close();
        if(patched.status!=rdlit::DataTxtPatchStatus::updated || after!=expected) {
            std::cerr<<"FAIL: data.txt surgical update: "<<patched.message<<" status="<<static_cast<int>(patched.status)
                     <<" bytes_match="<<(after==expected)<<" actual_size="<<after.size()<<" expected_size="<<expected.size()<<"\n";
            ok=false;
        }
        const auto readName=rdlit::readDataTxtField(fixture,"Nombre");
        const auto readBirth=rdlit::readDataTxtField(fixture,"Fecha Nacimiento");
        const auto readJob=rdlit::readDataTxtField(fixture,"Profesión","WORK & EDUCATION");
        const auto nestedOnly=rdlit::readDataTxtField(fixture,"DNI");
        if(readName.status!=rdlit::DataTxtPatchStatus::unchanged ||
           readName.value!="Alexia Elizabeth Olivares" ||
           readBirth.value!="24/10/2012" ||
           readJob.status!=rdlit::DataTxtPatchStatus::unchanged ||
           readJob.value!="analista de datos" ||
           nestedOnly.status!=rdlit::DataTxtPatchStatus::notFound) {
            std::cerr<<"FAIL: data.txt field reader/section scoping name="<<readName.value
                     <<" birth="<<readBirth.value<<" job="<<readJob.value
                     <<" statuses="<<static_cast<int>(readName.status)<<","<<static_cast<int>(readBirth.status)
                     <<","<<static_cast<int>(readJob.status)<<","<<static_cast<int>(nestedOnly.status)<<"\n";ok=false;
        }
        const auto jobPatch=rdlit::patchDataTxtField(
            fixture,"Profesión","consultora de datos","analista de datos","WORK & EDUCATION");
        const auto updatedJob=rdlit::readDataTxtField(fixture,"Profesión","WORK & EDUCATION");
        if(jobPatch.status!=rdlit::DataTxtPatchStatus::updated ||
           updatedJob.value!="consultora de datos") {
            std::cerr<<"FAIL: section-scoped nested field update\n";ok=false;
        }
        const auto conflict=rdlit::patchDataTxtField(fixture,"Nombre","Wrong name","Someone else");
        if(conflict.status!=rdlit::DataTxtPatchStatus::conflict) {
            std::cerr<<"FAIL: data.txt optimistic conflict was not rejected\n";ok=false;
        }
        const auto unchanged=rdlit::patchDataTxtField(fixture,"Nombre","Alexia Elizabeth Olivares");
        if(unchanged.status!=rdlit::DataTxtPatchStatus::unchanged) {
            std::cerr<<"FAIL: data.txt idempotent update was not detected\n";ok=false;
        }
        const auto ambiguous=fixtureDir/"ambiguous.txt";
        { std::ofstream out(ambiguous,std::ios::binary); out<<"Nombre: One\r\nNombre = Two\r\n"; }
        const auto rejected=rdlit::patchDataTxtField(ambiguous,"Nombre","Three");
        if(rejected.status!=rdlit::DataTxtPatchStatus::ambiguous) {
            std::cerr<<"FAIL: ambiguous top-level data.txt field was not rejected\n";ok=false;
        }
        const auto contactDir=fixtureDir/"Alexia";
        fs::create_directories(contactDir,ec);
        fs::copy_file(fixture,contactDir/"data.txt",fs::copy_options::overwrite_existing,ec);
        const auto unique=rdlit::resolveDataTxtContactByExactName(fixtureDir,"Alexia Elizabeth Olivares");
        const auto missing=rdlit::resolveDataTxtContactByExactName(fixtureDir,"Unknown Person");
        if(unique.status!=rdlit::DataTxtPatchStatus::unchanged || unique.matches!=1 ||
           missing.status!=rdlit::DataTxtPatchStatus::notFound) {
            std::cerr<<"FAIL: exact data.txt contact resolution status="<<static_cast<int>(unique.status)
                     <<" matches="<<unique.matches<<" message="<<unique.message<<"\n";ok=false;
        }
        const auto duplicateDir=fixtureDir/"duplicate";
        fs::create_directories(duplicateDir,ec);
        fs::copy_file(fixture,duplicateDir/"data.txt",fs::copy_options::overwrite_existing,ec);
        const auto duplicate=rdlit::resolveDataTxtContactByExactName(fixtureDir,"Alexia Elizabeth Olivares");
        if(duplicate.status!=rdlit::DataTxtPatchStatus::ambiguous || duplicate.matches!=2 ||
           !duplicate.contactDirectory.empty()) {
            std::cerr<<"FAIL: duplicate full-name contacts were not rejected as ambiguous\n";ok=false;
        }
        fs::remove_all(fixtureDir,ec);
    }

    std::string syntheticRootSetting;
#ifdef _WIN32
    char* syntheticEnvBuffer=nullptr;
    std::size_t syntheticEnvLength=0;
    if(_dupenv_s(&syntheticEnvBuffer,&syntheticEnvLength,"RDLIT_SYNTHETIC_CONTACTS")==0 && syntheticEnvBuffer) {
        syntheticRootSetting=syntheticEnvBuffer;
        std::free(syntheticEnvBuffer);
    }
#else
    if(const char* syntheticEnv=std::getenv("RDLIT_SYNTHETIC_CONTACTS")) syntheticRootSetting=syntheticEnv;
#endif
    if(!syntheticRootSetting.empty()) {
        const fs::path syntheticRoot=pathFromUtf8(syntheticRootSetting);
        std::size_t audited=0,invalid=0;
        std::error_code scanError;
        for(fs::directory_iterator it(syntheticRoot,fs::directory_options::skip_permission_denied,scanError),end;
            it!=end&&!scanError;it.increment(scanError)) {
            if(!it->is_directory(scanError)||scanError){scanError.clear();continue;}
            const auto data=it->path()/"data.txt";
            if(!fs::is_regular_file(data,scanError)||scanError){scanError.clear();continue;}
            ++audited;
            const auto name=rdlit::readDataTxtField(data,"Nombre");
            const auto birth=rdlit::readDataTxtField(data,"Fecha Nacimiento");
            const auto origin=rdlit::readDataTxtField(data,"País de origen");
            const auto residence=rdlit::readDataTxtField(data,"Residencia");
            const auto email=rdlit::readDataTxtField(data,"Correo");
            const auto profession=rdlit::readDataTxtField(data,"Profesión","WORK & EDUCATION");
            if(name.status!=rdlit::DataTxtPatchStatus::unchanged||name.value.empty()||
               birth.status!=rdlit::DataTxtPatchStatus::unchanged||birth.value.empty()||
               origin.status!=rdlit::DataTxtPatchStatus::unchanged||origin.value.empty()||
               residence.status!=rdlit::DataTxtPatchStatus::unchanged||residence.value.empty()||
               email.status!=rdlit::DataTxtPatchStatus::unchanged||email.value.empty()||
               profession.status!=rdlit::DataTxtPatchStatus::unchanged||profession.value.empty()) ++invalid;
        }
        if(scanError||audited!=6000||invalid!=0) {
            std::cerr<<"FAIL: synthetic data.txt corpus audit; profiles="<<audited
                     <<" invalid="<<invalid<<" scan_error="<<scanError.message()<<"\n";
            ok=false;
        } else {
            std::cout<<"PASS: synthetic data.txt corpus audit ("<<audited<<" profiles, 6 fields checked each)\n";
        }
    }

    auto created=rdlit::createPerson(testRoot,"Test Person","test@example.invalid","Line one\nLine two \\ preserved");
    if(!created.ok){std::cerr<<"FAIL: create: "<<created.message<<"\n";ok=false;}
    if(ok){
        auto read=rdlit::readPerson(testRoot,created.person.id);
        if(!read.ok||read.person.notes!=created.person.notes){std::cerr<<"FAIL: read/round-trip\n";ok=false;}
        auto updated=rdlit::updatePerson(testRoot,created.person.id,"email","updated@example.invalid");
        if(!updated.ok||updated.person.email!="updated@example.invalid"){std::cerr<<"FAIL: update\n";ok=false;}

        const std::string legacyAutomaticNotes =
            "Created from an explicit first-person contact introduction.\n"
            "Evidence: Synthetic migration evidence\n"
            "Source input: I-1234567-1-1\n"
            "User note: retained";
        const auto legacyNotesWrite=rdlit::updatePerson(
            testRoot,created.person.id,"notes",legacyAutomaticNotes);
        const auto migratedNotes=rdlit::readPerson(testRoot,created.person.id);
        const auto migratedDirectory=rdlit::personDirectoryPath(testRoot,created.person.id);
        std::ifstream migratedProfile(migratedDirectory/"profile.txt",std::ios::binary);
        std::ifstream migratedDossier(migratedDirectory/"dossier.txt",std::ios::binary);
        std::ostringstream migratedProfileText,migratedDossierText;
        migratedProfileText<<migratedProfile.rdbuf();
        migratedDossierText<<migratedDossier.rdbuf();
        const auto visibleMigratedProfile=migratedProfileText.str();
        const auto visibleMigratedDossier=migratedDossierText.str();
        if(!legacyNotesWrite.ok||!migratedNotes.ok||
           migratedNotes.person.notes!=legacyAutomaticNotes||
           migratedNotes.person.createdUtc!=created.person.createdUtc||
           migratedNotes.person.updatedUtc!=legacyNotesWrite.person.updatedUtc||
           visibleMigratedProfile.find("Created from an explicit first-person contact introduction.")!=std::string::npos||
           visibleMigratedProfile.find("Evidence:")!=std::string::npos||
           visibleMigratedProfile.find("Source input:")!=std::string::npos||
           visibleMigratedProfile.find("Notes: User note: retained")==std::string::npos||
           visibleMigratedProfile!=visibleMigratedDossier) {
            std::cerr<<"FAIL: legacy generated profile-note migration or user-note preservation\n";
            ok=false;
        } else {
            std::cout<<"PASS: legacy profile-note migration; user notes and profile timestamps preserved\n";
        }

        std::string error;auto found=rdlit::searchPeople(testRoot,"updated@example.invalid",error);
        if(!error.empty()||found.size()!=1||found.front().id!=created.person.id){std::cerr<<"FAIL: search\n";ok=false;}
        auto listed=rdlit::listPeople(testRoot,error);
        if(!error.empty()||listed.size()!=1){std::cerr<<"FAIL: list\n";ok=false;}
        const fs::path mismatchDir=testRoot/"P-12345";
        fs::create_directories(mismatchDir,ec);
        fs::copy_file(rdlit::personDirectoryPath(testRoot,created.person.id)/"profile.meta.txt",mismatchDir/"profile.meta.txt",fs::copy_options::overwrite_existing,ec);
        if(ec){std::cerr<<"FAIL: mismatch fixture: "<<ec.message()<<"\n";ok=false;}
        else {
            auto mismatch=rdlit::readPerson(testRoot,"P-12345");
            if(mismatch.ok){std::cerr<<"FAIL: reject mismatched directory ID\n";ok=false;}
            auto integrityList=rdlit::listPeople(testRoot,error);
            if(integrityList.size()!=1||error.find("ID-mismatched")==std::string::npos){std::cerr<<"FAIL: report corrupt/mismatched profiles\n";ok=false;}
        }
    }
    if(ok) {
        const auto inbox=testRoot/"Raw Data"/"Inbox";
        const std::string original="  First line\nSecond line  \n::literal \xC3\xB1";
        const std::string context="  User-supplied context  ";
        const auto captured=rdlit::captureRawText(inbox,original,context);
        if(!captured.ok) {
            std::cerr<<"FAIL: raw capture: "<<captured.message<<"\n";
            ok=false;
        } else {
            const auto loaded=rdlit::readRawInput(inbox,captured.record.id);
            if(!loaded.ok || loaded.originalText!=original || loaded.contextText!=context) {
                std::cerr<<"FAIL: raw capture round-trip/integrity: "<<loaded.message<<"\n";
                ok=false;
            }
            // Privacy regression: credentials are removed before any Raw Data
            // payload or manifest is committed; integrity describes the sanitized copy.
            const std::string sensitiveOriginal =
                "Password: SYNTHETIC_PASS_12345.\n"
                "GitHub token ghp_ABCDEFGHIJKLMNOPQRSTUVWXYZ123456.\n"
                "Authorization Bearer abcdefghijklmnopqrstuvwxyz012345.\n-----BEGIN PRIVATE KEY-----\nSYNTHETIC_PRIVATE_KEY_MATERIAL\n-----END PRIVATE KEY-----";
            const std::string sensitiveContext =
                "token=CONTEXT_SYNTHETIC_TOKEN_98765";
            const auto sanitized=rdlit::captureRawText(
                inbox,sensitiveOriginal,sensitiveContext);
            bool privacyValid=sanitized.ok&&sanitized.record.redactionCount==5&&
                sanitized.record.redactionCategories.find("credential")!=std::string::npos&&
                sanitized.record.redactionCategories.find("api_token")!=std::string::npos&&
                sanitized.record.redactionCategories.find("bearer_token")!=std::string::npos;
            if(privacyValid) {
                const auto sanitizedRead=rdlit::readRawInput(inbox,sanitized.record.id);
                privacyValid=sanitizedRead.ok&&sanitizedRead.record.redactionCount==5&&
                    sanitizedRead.originalText.find("SYNTHETIC_PASS_12345")==std::string::npos&&
                    sanitizedRead.originalText.find("ghp_ABCDEFGHIJKLMNOPQRSTUVWXYZ123456")==std::string::npos&&
                    sanitizedRead.originalText.find("abcdefghijklmnopqrstuvwxyz012345")==std::string::npos&&
                    sanitizedRead.contextText.find("CONTEXT_SYNTHETIC_TOKEN_98765")==std::string::npos&&
                    sanitizedRead.originalText.find("SYNTHETIC_PRIVATE_KEY_MATERIAL")==std::string::npos&&
                    sanitized.record.redactionCategories.find("private_key")!=std::string::npos&&
                    sanitizedRead.originalText.find("[REDACTED]")!=std::string::npos&&
                    sanitizedRead.contextText.find("[REDACTED]")!=std::string::npos;

                // Construct a legacy V1 manifest over the same verified payload.
                // V1 remains readable and is upgraded only on a later state write.
                const std::string legacyId="I-1234567-1-1";
                const fs::path legacyDir=inbox/legacyId;
                std::error_code legacyError;
                fs::create_directories(legacyDir,legacyError);
                if(legacyError) privacyValid=false;
                if(privacyValid) {
                    fs::copy_file(inbox/sanitized.record.id/"original.txt",
                        legacyDir/"original.txt",fs::copy_options::overwrite_existing,legacyError);
                    if(!legacyError&&!sanitized.record.contextFile.empty()) {
                        fs::copy_file(inbox/sanitized.record.id/"context.txt",
                            legacyDir/"context.txt",fs::copy_options::overwrite_existing,legacyError);
                    }
                    std::ifstream modernManifest(
                        inbox/sanitized.record.id/"manifest.txt",std::ios::binary);
                    std::ofstream legacyManifest(
                        legacyDir/"manifest.txt",std::ios::binary|std::ios::trunc);
                    std::string manifestLine;
                    if(!std::getline(modernManifest,manifestLine)||!legacyManifest) privacyValid=false;
                    if(privacyValid) legacyManifest<<"RDLIT_RAW_INPUT_V1\n";
                    while(privacyValid&&std::getline(modernManifest,manifestLine)) {
                        if(manifestLine.rfind("redaction_",0)==0) continue;
                        if(manifestLine.rfind("id=",0)==0) manifestLine="id="+legacyId;
                        legacyManifest<<manifestLine<<'\n';
                    }
                    modernManifest.close();
                    legacyManifest.close();
                    if(legacyError||!legacyManifest) privacyValid=false;
                    if(privacyValid) {
                        const auto legacyRead=rdlit::readRawInput(inbox,legacyId);
                        privacyValid=legacyRead.ok&&legacyRead.record.id==legacyId&&
                            legacyRead.originalText==sanitizedRead.originalText&&
                            legacyRead.contextText==sanitizedRead.contextText;
                    }
                }
                std::error_code cleanupError;
                fs::remove_all(legacyDir,cleanupError);
            }
            if(!privacyValid) {
                std::cerr<<"FAIL: pre-persistence secret redaction or V1 manifest compatibility\n";
                ok=false;
            } else {
                std::cout<<"PASS: Raw Data redaction before disk write + sanitized SHA-256 + legacy V1 manifest compatibility\n";
            }
            std::string rawError;
            const auto rawList=rdlit::listRawInputs(inbox,rawError);
            if(!rawError.empty() || rawList.size()!=2 ||
               std::none_of(rawList.begin(),rawList.end(),[&](const rdlit::RawInputRecord& record){return record.id==captured.record.id;}) ||
               std::none_of(rawList.begin(),rawList.end(),[&](const rdlit::RawInputRecord& record){return record.id==sanitized.record.id;})) {
                std::cerr<<"FAIL: raw input listing: "<<rawError<<"\n";
                ok=false;
            }

            // Introduction-only contacts must retain provenance even with zero facts.
            {
                const auto introRoot = testRoot / "Introduction Provenance";
                const auto introInbox = introRoot / "Raw Data" / "Inbox";
                const auto introPersons = introRoot / "Personas";
                const std::string introText = "He conocido a IntroOnly Synthetic";
                const auto introRaw = rdlit::captureRawText(introInbox, introText);
                bool introValid = introRaw.ok;
                if (introValid) {
                    rdlit::AiExtractionResult introProposal;
                    introProposal.ok = true;
                    introProposal.persons.push_back({"IntroOnly Synthetic", introText});
                    const auto appliedIntro = rdlit::applyVerifiedFacts(
                        introPersons, introRoot / "Review", introRaw.record.id,
                        introRaw.record.originalSha256, introProposal);
                    std::string introError;
                    const auto introPeople = rdlit::listPeople(introPersons, introError);
                    introValid = appliedIntro.ok && !appliedIntro.needsReview &&
                        appliedIntro.profilesCreated == 1 && appliedIntro.factsAdded == 0 &&
                        introPeople.size() == 1 && introError.empty();

                    if (introValid) {
                        const auto directory = rdlit::personDirectoryPath(introPersons, introPeople.front().id);
                        const auto sourceFile = directory / "sources" / (introRaw.record.id + ".txt");
                        std::ifstream sourceInput(sourceFile, std::ios::binary);
                        const std::string sourceRecord(
                            (std::istreambuf_iterator<char>(sourceInput)), std::istreambuf_iterator<char>());
                        std::ifstream profileInput(directory / "profile.txt", std::ios::binary);
                        const std::string rendered(
                            (std::istreambuf_iterator<char>(profileInput)), std::istreambuf_iterator<char>());
                        const auto metadata = rdlit::readPerson(introPersons, introPeople.front().id);

                        std::string decodedEvidence;
                        std::string evidenceHex;
                        std::istringstream sourceLines(sourceRecord);
                        std::string sourceLine;
                        while (std::getline(sourceLines, sourceLine)) {
                            if (sourceLine.rfind("evidence_hex=", 0) == 0)
                                evidenceHex = sourceLine.substr(13);
                        }
                        const bool evidenceValid = decodeHex(evidenceHex, decodedEvidence) &&
                            decodedEvidence == introText;
                        const bool sourceValid = !sourceInput.bad() &&
                            sourceRecord.find("RDLIT_PROFILE_SOURCE_V1\n") == 0 &&
                            sourceRecord.find("source_type=contact_introduction\n") != std::string::npos &&
                            sourceRecord.find("raw_input_id=" + introRaw.record.id + "\n") != std::string::npos &&
                            sourceRecord.find("source_sha256=" + introRaw.record.originalSha256 + "\n") != std::string::npos &&
                            evidenceValid && metadata.ok && metadata.person.notes.empty() &&
                            rendered == "Full Name: IntroOnly Synthetic\n";

                        const auto replay = rdlit::applyVerifiedFacts(
                            introPersons, introRoot / "Review", introRaw.record.id,
                            introRaw.record.originalSha256, introProposal);
                        std::size_t sourceCount = 0;
                        std::error_code countEc;
                        const auto sourceDirectory = directory / "sources";
                        if (fs::is_directory(sourceDirectory, countEc) && !countEc) {
                            for (fs::directory_iterator it(sourceDirectory, countEc), end;
                                 it != end && !countEc; it.increment(countEc)) {
                                if (it->is_regular_file(countEc) && !countEc) ++sourceCount;
                                countEc.clear();
                            }
                        }
                        std::ifstream replayedInput(directory / "profile.txt", std::ios::binary);
                        const std::string replayed(
                            (std::istreambuf_iterator<char>(replayedInput)), std::istreambuf_iterator<char>());
                        introValid = sourceValid && replay.ok && !replay.needsReview &&
                            sourceCount == 1 && !countEc &&
                            replayed == "Full Name: IntroOnly Synthetic\n";
                    }
                }

                if (!introValid) {
                    std::cerr << "FAIL: introduction-only profile lost or corrupted its Raw Data provenance link\n";
                    ok = false;
                } else {
                    std::cout << "PASS: introduction-only provenance (dedicated link, empty user notes, evidence, idempotent replay)\n";
                }
            }
            // Structured dossier persistence regression: all supported attribute
            // families must survive storage, aggregation, duplicate replay and conflict.
            if(ok) {
                const auto dossierPersons=testRoot/"Dossier Integration"/"Personas";
                const auto dossierReview=testRoot/"Dossier Integration"/"Review";
                rdlit::AiExtractionResult dossierProposal;
                dossierProposal.ok=true;
                dossierProposal.persons.push_back({
                    "Dossier Synthetic","He conocido a Dossier Synthetic"});
                dossierProposal.facts={
                    {"Dossier Synthetic","birth_date","2002-03-14","Dossier Synthetic nacio el 2002-03-14"},
                    {"Dossier Synthetic","age","67","Dossier Synthetic tiene 67 años"},
                    {"Dossier Synthetic","origin_country","Espana","Dossier Synthetic es de Espana"},
                    {"Dossier Synthetic","phone","+34 600 000 001","Dossier Synthetic telefono +34 600 000 001"},
                    {"Dossier Synthetic","email","dossier@example.invalid","Dossier Synthetic usa dossier@example.invalid"},
                    {"Dossier Synthetic","instagram","@dossier.synthetic","Dossier Synthetic usa @dossier.synthetic"},
                    {"Dossier Synthetic","personality_traits","organizado","Dossier Synthetic es organizado"},
                    {"Dossier Synthetic","hobbies","ajedrez","Dossier Synthetic disfruta del ajedrez"},
                    {"Dossier Synthetic","hobbies","ciclismo","Dossier Synthetic disfruta del ciclismo"},
                    {"Dossier Synthetic","friend_relationship","amigo de Alex","Dossier Synthetic es amigo de Alex"},
                    {"Dossier Synthetic","preferences","cafe sin azucar","Dossier Synthetic prefiere cafe sin azucar"},
                    {"Dossier Synthetic","radio_license_class","clase A","Dossier Synthetic tiene licencia de radioaficionado de clase A"}
                };
                const auto stored=rdlit::applyVerifiedFacts(
                    dossierPersons,dossierReview,captured.record.id,
                    captured.record.originalSha256,dossierProposal);
                std::string dossierError;
                const auto dossierPeople=rdlit::listPeople(dossierPersons,dossierError);
                bool dossierValid=stored.ok&&!stored.needsReview&&
                    stored.profilesCreated==1&&stored.factsAdded==12&&
                    dossierPeople.size()==1&&dossierError.empty();
                if(dossierValid) {
                    const auto directory=rdlit::personDirectoryPath(
                        dossierPersons,dossierPeople.front().id);
                    const fs::path renderedPath=directory/"dossier.txt";
                    const fs::path templatePath=directory/"dossier.template.txt";
                    std::ifstream renderedFile(renderedPath,std::ios::binary);
                    const std::string rendered(
                        (std::istreambuf_iterator<char>(renderedFile)),
                        std::istreambuf_iterator<char>());
                    renderedFile.close();
                    dossierValid=rendered.rfind("Full Name: Dossier Synthetic\n",0)==0&&
                        rendered.find("Age: 67\n")!=std::string::npos&&
                        rendered.find("Birth Date: 2002-03-14\n")!=std::string::npos&&
                        rendered.find("Phone: +34 600 000 001\n")!=std::string::npos&&
                        rendered.find("Email: dossier@example.invalid\n")!=std::string::npos&&
                        rendered.find("Instagram: @dossier.synthetic\n")!=std::string::npos&&
                        rendered.find("Personality Traits: organizado\n")!=std::string::npos&&
                        rendered.find("Hobbies: ajedrez | ciclismo\n")!=std::string::npos&&
                        rendered.find("Friend Relationship: amigo de Alex\n")!=std::string::npos&&
                        rendered.find("Preferences: cafe sin azucar\n")!=std::string::npos&&
                        rendered.find("Radio License Class: clase A\n")!=std::string::npos&&
                        rendered.find("source_events") == std::string::npos&&
                        rendered.find("[IDENTITY]") == std::string::npos&&
                        !fs::exists(templatePath);
                    const auto replay=rdlit::applyVerifiedFacts(
                        dossierPersons,dossierReview,captured.record.id,
                        captured.record.originalSha256,dossierProposal);
                    dossierValid=dossierValid&&replay.ok&&!replay.needsReview&&
                        replay.factsAdded==0&&replay.factsUnchanged==12;
                    // Dynamic field identifiers must be accepted when safe and rejected before they can become filesystem paths.
                    const auto invalidRaw=rdlit::captureRawText(
                        inbox,"Dossier Synthetic supplied an invalid dynamic field identifier.");
                    if(!invalidRaw.ok) dossierValid=false;
                    else {
                        rdlit::AiExtractionResult invalidField;
                        invalidField.ok=true;
                        invalidField.facts.push_back({
                            "Dossier Synthetic","../../../../outside_probe","escaped",
                            "Dossier Synthetic supplied an invalid dynamic field identifier"});
                        const auto rejected=rdlit::applyVerifiedFacts(
                            dossierPersons,dossierReview,invalidRaw.record.id,
                            invalidRaw.record.originalSha256,invalidField);
                        const auto escapedFile=testRoot/"outside_probe.txt";
                        dossierValid=dossierValid&&rejected.ok&&rejected.needsReview&&
                            !fs::exists(escapedFile);
                    }
                    const auto ageRaw=rdlit::captureRawText(
                        inbox,"Dossier Synthetic nació el 14 de marzo de 2002.");
                    if(!ageRaw.ok) dossierValid=false;
                    else {
                        rdlit::AiExtractionResult derivedAge;
                        derivedAge.ok=true;
                        derivedAge.facts.push_back({
                            "Dossier Synthetic","age","24 años",
                            "Dossier Synthetic nació el 14 de marzo de 2002"});
                        const auto rejectedAge=rdlit::applyVerifiedFacts(
                            dossierPersons,dossierReview,ageRaw.record.id,
                            ageRaw.record.originalSha256,derivedAge);
                        std::ifstream ageFile(
                            rdlit::personDirectoryPath(dossierPersons,dossierPeople.front().id)/"facts"/"age.txt",
                            std::ios::binary);
                        const std::string ageRecord(
                            (std::istreambuf_iterator<char>(ageFile)),
                            std::istreambuf_iterator<char>());
                        dossierValid=dossierValid&&rejectedAge.ok&&rejectedAge.needsReview&&
                            ageRecord.find("value=67\n")!=std::string::npos;
                    }
                    const auto changedRaw=rdlit::captureRawText(
                        inbox,"Dossier Synthetic cambio su telefono a +34 600 000 002");
                    if(!changedRaw.ok) dossierValid=false;
                    else {
                        rdlit::AiExtractionResult conflict;
                        conflict.ok=true;
                        conflict.facts.push_back({
                            "Dossier Synthetic","phone","+34 600 000 002",
                            "Dossier Synthetic cambio su telefono a +34 600 000 002"});
                        const auto conflicted=rdlit::applyVerifiedFacts(
                            dossierPersons,dossierReview,changedRaw.record.id,
                            changedRaw.record.originalSha256,conflict);
                        std::ifstream afterFile(renderedPath,std::ios::binary);
                        const std::string after(
                            (std::istreambuf_iterator<char>(afterFile)),
                            std::istreambuf_iterator<char>());
                        dossierValid=dossierValid&&conflicted.ok&&conflicted.needsReview&&
                            after.find("Phone: +34 600 000 001")!=std::string::npos&&
                            after.find("+34 600 000 002")==std::string::npos;
                    }
                }
                if(!dossierValid) {
                    std::cerr<<"FAIL: structured dossier persistence/aggregation/replay/conflict test";
                    if(!dossierError.empty()) std::cerr<<": "<<dossierError;
                    std::cerr<<"\n";
                    ok=false;
                } else {
                    std::cout<<"PASS: plain-list dossier persistence (12 facts, open attributes, explicit-age grounding, derived-age rejection, path safety, multi-value merge, duplicate replay, scalar conflict preservation)\n";
                }
            }
            // 100-person filesystem scale regression: create complete dossiers
            // through the production persistence API without invoking the LLM.
            {
                const auto scalePersons=testRoot/"100 Person Scale"/"Personas";
                const auto scaleReview=testRoot/"100 Person Scale"/"Review";
                const std::vector<std::string> firstNames={
                    "ScaleA","ScaleB","ScaleC","ScaleD","ScaleE",
                    "ScaleF","ScaleG","ScaleH","ScaleI","ScaleJ"
                };
                const std::vector<std::string> lastNames={
                    "Abarca","Acosta","Benitez","Calderon","Delgado",
                    "Esteban","Fuentes","Garcia","Herrera","Iglesias"
                };
                std::vector<std::string> scaleIds;
                bool scaleValid=true;
                std::size_t scaleFacts=0;
                for(const auto& first:firstNames) {
                    for(const auto& last:lastNames) {
                        const std::string name=first+" "+last;
                        const std::string digits=std::to_string(600000000+scaleIds.size()+1);
                        const std::string phone="+34 "+digits;
                        const std::string email="scale"+std::to_string(scaleIds.size()+1)+"@example.invalid";
                        const std::string source=
                            "He conocido a "+name+". "+
                            name+" nacio el 1998-02-17; "+
                            name+" es de Espana; "+
                            name+" telefono "+phone+"; "+
                            name+" email "+email+"; "+
                            name+" disfruta de ciclismo.";
                        const auto raw=rdlit::captureRawText(inbox,source);
                        if(!raw.ok) {scaleValid=false;break;}

                        rdlit::AiExtractionResult proposal;
                        proposal.ok=true;
                        proposal.persons.push_back({name,"He conocido a "+name});
                        proposal.facts={
                            {name,"birth_date","1998-02-17",source},
                            {name,"origin_country","Espana",source},
                            {name,"phone",phone,source},
                            {name,"email",email,source},
                            {name,"hobbies","ciclismo",source}
                        };
                        const auto applied=rdlit::applyVerifiedFacts(
                            scalePersons,scaleReview,raw.record.id,
                            raw.record.originalSha256,proposal);
                        if(!applied.ok||applied.needsReview||
                           applied.profilesCreated!=1||applied.factsAdded!=5) {
                            scaleValid=false;
                            break;
                        }
                        scaleIds.push_back(name);
                        scaleFacts+=applied.factsAdded;
                    }
                    if(!scaleValid) break;
                }

                std::string scaleError;
                const auto scalePeople=rdlit::listPeople(scalePersons,scaleError);
                if(!scaleError.empty()||scalePeople.size()!=100||
                   scaleIds.size()!=100||scaleFacts!=500) scaleValid=false;

                if(scaleValid) {
                    for(const auto& person:scalePeople) {
                        const auto dir=rdlit::personDirectoryPath(scalePersons,person.id);
                        const auto profile=dir/"profile.txt";
                        const auto templ=dir/"dossier.template.txt";
                        const auto meta=dir/"profile.meta.txt";
                        std::ifstream profileFile(profile,std::ios::binary);
                        std::string rendered(
                            (std::istreambuf_iterator<char>(profileFile)),
                            std::istreambuf_iterator<char>());
                        if(profileFile.bad()||fs::exists(templ)||!fs::exists(meta)||
                           rendered.rfind("Full Name: "+person.name+"\n",0)!=0||
                           rendered.find("Birth Date: 1998-02-17")==std::string::npos||
                           rendered.find("Phone: +34 600000") == std::string::npos||
                           rendered.find("Hobbies: ciclismo")==std::string::npos||
                           rendered.find("source_events")!=std::string::npos) {
                            scaleValid=false;
                            break;
                        }
                    }
                }
                if(!scaleValid) {
                    std::cerr<<"FAIL: 100-person filesystem scale test (profiles="<<scalePeople.size()
                             <<", facts="<<scaleFacts<<", ids="<<scaleIds.size()<<")\n";
                    ok=false;
                } else {
                    std::cout<<"PASS: 100-person filesystem scale (100 profiles, 500 facts, 100 Raw Data sources, 100 rendered dossiers)\n";
                }
            }
            // AI proposals must never create parallel profile records when
            // no uniquely matched existing contact is available.
            {
                const auto guardedPersons = testRoot/"AI Guard"/"Personas";
                const auto guardedReview = testRoot/"AI Guard"/"Review";
                rdlit::AiExtractionResult proposal;
                proposal.ok = true;
                proposal.persons.push_back({"Synthetic Contact", "Synthetic Contact"});
                proposal.facts.push_back({
                    "Synthetic Contact", "origin_country", "Spain",
                    "Synthetic Contact is from Spain"});
                const auto applied = rdlit::applyVerifiedFacts(
                    guardedPersons, guardedReview, captured.record.id,
                    captured.record.originalSha256, proposal);
                const bool noProfilesCreated =
                    !fs::exists(guardedPersons) ||
                    fs::is_empty(guardedPersons, ec);
                if(!applied.ok || !applied.needsReview ||
                   applied.profilesCreated != 0 || !noProfilesCreated) {
                    std::cerr<<"FAIL: unmatched AI proposal created or changed a contact profile\n";
                    ok=false;
                }
            }

            const auto introduced=rdlit::findExplicitContactIntroductions("He conocido a Maria");
            const auto negated=rdlit::findExplicitContactIntroductions("No he conocido a Maria.");
            const auto questioned=rdlit::findExplicitContactIntroductions("He conocido a Maria?");
            const auto quoted=rdlit::findExplicitContactIntroductions("\"He conocido a Maria\"");
            if(introduced.size()!=1||introduced.front().name!="Maria"||
               introduced.front().evidence!="He conocido a Maria"||
               !negated.empty()||!questioned.empty()||!quoted.empty()) {
                std::cerr<<"FAIL: explicit contact introduction safety boundaries\n";
                ok=false;
            }
            // High-volume deterministic introduction stress: casing variants
            // must survive, while negated/questioned/quoted mentions stay out.
            {
                std::size_t accepted=0, rejected=0;
                for(int i=0;i<1000;++i) {
                    const std::string name=(i%5==0?"maria":i%5==1?"MARIA":i%5==2?"José":i%5==3?"ana-maria":"o'connor");
                    const std::string trigger=(i%6==0?"he conocido a ":
                        i%6==1?"acabo de conocer a ":i%6==2?"conoci a ":
                        i%6==3?"conocí a ":i%6==4?"me han presentado a ":
                        "me presentaron a ");
                    const std::string evidence=trigger+name;
                    const auto found=rdlit::findExplicitContactIntroductions(evidence);
                    if(found.size()==1&&found.front().name==name&&
                       found.front().evidence==evidence) ++accepted;
                }
                for(int i=0;i<500;++i) {
                    const std::string name=(i%5==0?"maria":i%5==1?"MARIA":i%5==2?"José":i%5==3?"ana-maria":"o'connor");
                    const auto neg=rdlit::findExplicitContactIntroductions(
                        "no he conocido a "+name);
                    const auto q=rdlit::findExplicitContactIntroductions(
                        "he conocido a "+name+"?");
                    const auto quote=rdlit::findExplicitContactIntroductions(
                        "\"he conocido a "+name+"\"");
                    if(neg.empty()&&q.empty()&&quote.empty()) ++rejected;
                }
                if(accepted!=1000||rejected!=500) {
                    std::cerr<<"FAIL: introduction stress (accepted="<<accepted
                             <<"/1000, safety rejects="<<rejected<<"/500)\n";
                    ok=false;
                } else {
                    std::cout<<"PASS: introduction stress (1000 lowercase positives; 1500 safety negatives)\n";
                }
            }
            {
                const auto introPersons=testRoot/"AI Introduction"/"Personas";
                const auto introReview=testRoot/"AI Introduction"/"Review";
                rdlit::AiExtractionResult proposal;
                proposal.ok=true;
                proposal.persons.push_back({"Synthetic Contact","He conocido a Synthetic Contact"});
                const auto first=rdlit::applyVerifiedFacts(introPersons,introReview,
                    captured.record.id,captured.record.originalSha256,proposal);
                std::string introError;
                const auto firstPeople=rdlit::listPeople(introPersons,introError);
                const auto second=rdlit::applyVerifiedFacts(introPersons,introReview,
                    captured.record.id,captured.record.originalSha256,proposal);
                const auto secondPeople=rdlit::listPeople(introPersons,introError);
                if(!first.ok||first.needsReview||first.profilesCreated!=1||
                   firstPeople.size()!=1||firstPeople.front().name!="Synthetic Contact"||
                   !second.ok||second.needsReview||second.profilesCreated!=0||
                   secondPeople.size()!=1||!introError.empty()) {
                    std::cerr<<"FAIL: explicit introduction contact creation/idempotency\n";
                    ok=false;
                }
            }

            {
                const auto introPersons=testRoot/"AI Introduction"/"Personas";
                const auto introReview=testRoot/"AI Introduction"/"Review";
                std::string introError;
                const auto incidentalRaw=rdlit::captureRawText(
                    inbox,"I mentioned Synthetic Mention.");
                if(!incidentalRaw.ok) {
                    std::cerr<<"FAIL: create incidental-mention review fixture\n";
                    ok=false;
                } else {
                    rdlit::AiExtractionResult incidental;
                    incidental.ok=true;
                    incidental.persons.push_back({
                        "Synthetic Mention","Synthetic Mention"});
                    const auto applied=rdlit::applyVerifiedFacts(
                        introPersons,introReview,incidentalRaw.record.id,
                        incidentalRaw.record.originalSha256,incidental);
                    const auto peopleAfter=rdlit::listPeople(introPersons,introError);
                    std::ifstream reviewFile(
                        introReview/(incidentalRaw.record.id+".txt"),std::ios::binary);
                    const std::string reviewText(
                        (std::istreambuf_iterator<char>(reviewFile)),
                        std::istreambuf_iterator<char>());
                    if(!applied.ok||!applied.needsReview||
                       applied.profilesCreated!=0||peopleAfter.size()!=1||
                       reviewText.find(
                         "evidence_hex=53796e746865746963204d656e74696f6e")==std::string::npos||
                       !introError.empty()) {
                        std::cerr<<"FAIL: incidental mention must be reviewed with exact evidence\n";
                        ok=false;
                    }
                }
            }

            // Strict ISO date recognition is deterministic and model-independent.
            const auto strictIso = rdlit::normalizeBirthDateEvidence(
                "Synthetic ISO Contact nació el 2012-04-05.");
            const auto malformedIso = rdlit::normalizeBirthDateEvidence(
                "Synthetic ISO Contact nació el 2012-4-5.");
            const auto impossibleIso = rdlit::normalizeBirthDateEvidence(
                "Synthetic ISO Contact nació el 2012-02-30.");
            const auto embeddedIso = rdlit::normalizeBirthDateEvidence(
                "Synthetic ISO Contact nació el 20120-04-05.");
            const auto suffixedIso = rdlit::normalizeBirthDateEvidence(
                "Synthetic ISO Contact nació el 2012-04-050.");
            const auto multipleIso = rdlit::normalizeBirthDateEvidence(
                "Synthetic ISO Contact nació el 2012-04-05 y también el 2013-04-05.");
            const auto adjacentPrefix = rdlit::normalizeBirthDateEvidence(
                "Synthetic ISO Contact nació en ref2012-04-05.");
            const auto adjacentSuffix = rdlit::normalizeBirthDateEvidence(
                "Synthetic ISO Contact nació el 2012-04-05x.");
            if(!strictIso || *strictIso != "2012-04-05" ||
               malformedIso || impossibleIso || embeddedIso || suffixedIso ||
               multipleIso || adjacentPrefix || adjacentSuffix) {
                std::cerr<<"FAIL: strict ISO birth-date normalization boundaries"<<'\n';
                ok=false;
            }
            {
                std::fstream corrupt(inbox/captured.record.id/"original.txt",
                    std::ios::binary|std::ios::in|std::ios::out);
                corrupt.seekp(0);
                corrupt.put('!');
                corrupt.flush();
                if(!corrupt) { std::cerr<<"FAIL: corruption fixture\n"; ok=false; }
            }
            const auto rejected=rdlit::readRawInput(inbox,captured.record.id);
            if(rejected.ok || rejected.message.find("SHA-256")==std::string::npos) {
                std::cerr<<"FAIL: corrupted raw original was not rejected\n";
                ok=false;
            }
        }
        const auto empty=rdlit::captureRawText(inbox,"");
        if(empty.ok) {
            std::cerr<<"FAIL: empty raw input should not be committed\n";
            ok=false;
        }
    }
    fs::remove_all(testRoot,ec);if(ec){std::cerr<<"FAIL: test cleanup: "<<ec.message()<<"\n";ok=false;}
    if(ok)std::cout<<"SELF-TEST PASSED: contacts + raw capture + context separation + SHA-256 integrity rejection.\n";
    return ok;
}
void printDeliverySummary(const std::string& input) {
    bool valid = false;
    const auto args = tokenize(input, valid);
    if (!valid || args.size() != 7 || lower(args[0]) != ":delivery") {
        std::cout << "\n[ERROR] Syntax: :delivery <values-edited> <values-added> <values-removed> <documents-edited> <documents-added> <documents-removed>\n\n";
        return;
    }
    unsigned long long counts[6]{};
    for (std::size_t i = 0; i < 6; ++i) {
        const auto& token = args[i + 1];
        if (token.empty() || token.front() == '-') {
            std::cout << "\n[ERROR] Delivery counters must be non-negative integers.\n\n";
            return;
        }
        const auto parsed = std::from_chars(token.data(), token.data() + token.size(), counts[i]);
        if (parsed.ec != std::errc{} || parsed.ptr != token.data() + token.size()) {
            std::cout << "\n[ERROR] Invalid delivery counter: " << token << "\n\n";
            return;
        }
    }
    std::cout << "\n" << g_terminal.paint(Tone::accent, "DELIVERY SUMMARY") << "\n"
              << g_terminal.paint(Tone::primary, "  VALUES") << "\n"
              << "    " << g_terminal.paint(Tone::accent, "• Edited  : " + std::to_string(counts[0])) << "\n"
              << "    " << g_terminal.paint(Tone::success, "• Added   : +" + std::to_string(counts[1])) << "\n"
              << "    " << g_terminal.paint(Tone::error, "• Removed : -" + std::to_string(counts[2])) << "\n"
              << g_terminal.paint(Tone::primary, "  DOCUMENTS") << "\n"
              << "    " << g_terminal.paint(Tone::accent, "• Edited  : " + std::to_string(counts[3])) << "\n"
              << "    " << g_terminal.paint(Tone::success, "• Added   : +" + std::to_string(counts[4])) << "\n"
              << "    " << g_terminal.paint(Tone::error, "• Removed : -" + std::to_string(counts[5])) << "\n\n";
}
bool handleCommand(const std::string& input,RuntimePaths& p) {
    const auto clean=trim(input);
    const bool explicitCommand=!input.empty() && input.front()==':';
    const auto cmd=explicitCommand?lower(clean):std::string{};
    std::string requested;
    if(cmd==":help"||cmd=="help")printHelp();
    else if(cmd==":status"||cmd=="status")showStatus(p);
    else if(cmd==":storage"||cmd=="storage")showStorage(p);
    else if(explicitCommand && extractStoragePath(clean,requested))changeStorage(p,requested);
    else if(cmd.rfind(":storage set",0)==0)std::cout<<"\n[ERROR] Invalid path syntax. Quote paths containing spaces.\n\n";
    else if(cmd==":scan"||cmd=="scan")scanRawData(p);
    else if(cmd==":model"||cmd=="model")showModel(p);
    else if(cmd==":ask"||cmd.rfind(":ask ",0)==0) {
        const std::string question = clean.size() > 4 ? trim(clean.substr(4)) : std::string{};
        std::cout << "\n" << g_terminal.paint(Tone::accent, "RDLIT LOCAL ASSISTANT") << "\n";
        if (!p.aiEnabled || p.aiBackend != "ollama") {
            std::cout << g_terminal.paint(Tone::error, "[ERROR] ")
                      << "The local assistant is disabled in config/rdlit.toml.\n\n";
        } else {
            const auto answer = rdlit::askLocalModel(
                p.assistantModel, buildRdlitWorkspaceContext(p), {}, question);
            if (answer.ok) std::cout << answer.response << "\n\n";
            else std::cout << g_terminal.paint(Tone::error, "[ERROR] ") << answer.error << "\n\n";
        }
    }
    else if(cmd==":delivery"||cmd.rfind(":delivery ",0)==0)printDeliverySummary(clean);
    else if(cmd.rfind(":review",0)==0)handleReview(clean,p);
    else if(cmd.rfind(":capture",0)==0)beginRawCapture(clean,p);
    else if(cmd.rfind(":input",0)==0)handleRawInput(clean,p);
    else if(cmd.rfind(":person",0)==0)handlePerson(clean,p);
    else if(cmd==":clear"||cmd=="clear"){
#ifdef _WIN32
        std::system("cls");
#else
        std::cout<<"\033[2J\033[H";
#endif
        printBanner();
    } else if(cmd==":quit"||cmd==":exit"||cmd=="quit"||cmd=="exit")return false;
    else if(cmd.rfind("::",0)==0) {
        std::string raw=input;
        const auto first=raw.find_first_not_of(" \t\r\n");
        if(first!=std::string::npos) raw.erase(first,1);
        reportCapture(rdlit::captureRawText(p.storage.rawInbox,raw), p);
    } else if(!input.empty() && !explicitCommand) {
        reportCapture(rdlit::captureRawText(p.storage.rawInbox,input), p);
    } else if(!clean.empty()) {
        std::cout<<"\n[ERROR] Unknown command. Use :help, or prefix raw text with :: when it begins with ':'.\n\n";
    }
    return true;
}
#include "tui_impl.inc"
}
int main(int argc,char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);SetConsoleCP(CP_UTF8);
#endif
std::error_code rootError;
    const fs::path executablePath=fs::absolute(fs::path(argv[0]),rootError);
    const fs::path root=rootError?fs::current_path():executablePath.parent_path();
    RuntimePaths p;p.root=root;p.configFile=root/"config"/"rdlit.toml";p.models=root/"models";p.logs=root/"logs";
    const auto config=rdlit::loadConfig(p.configFile,root);p.storage=rdlit::makeStorageLayout(config.storageRoot);
    p.aiEnabled=config.aiEnabled;p.aiBackend=config.aiBackend;p.aiModel=config.aiModel;p.assistantModel=config.assistantModel;
    std::error_code ec;
    if(!config.createStorageIfMissing&&!fs::exists(p.storage.root,ec))p.storageState={false,"Storage root does not exist and create_if_missing is disabled."};
    else p.storageState=rdlit::prepareStorage(p.storage);
    if(argc>1&&std::string_view(argv[1])=="--self-test")return selfTest(p)?0:1;
    if(p.storageState.ok) {
        std::size_t refreshed=0,failed=0;
        std::string migrationError;
        if(!rdlit::refreshAllPersonDossiers(p.storage.persons,refreshed,failed,migrationError)) {
            std::cout<<"[PROFILE WARNING] "<<migrationError<<"\n";
        } else if(refreshed>0) {
            std::cout<<"[PROFILE MIGRATION] "<<refreshed<<" profile dossiers checked; metadata preserved.\n";
        }
    }
    if(tuiHasInteractiveConsole()) {
        runTerminalUi(p);
        return 0;
    }
    printBanner();std::cout<<"Type :help to begin.\n";
    if(!p.storageState.ok)std::cout<<"[WARNING] Storage unavailable: "<<p.storageState.message<<"\n";
    std::string line;
    while(true){std::cout<<g_terminal.paint(Tone::primary,"RDLIT> ")<<std::flush;if(!std::getline(std::cin,line))break;if(line.size()>=3&&static_cast<unsigned char>(line[0])==239&&static_cast<unsigned char>(line[1])==187&&static_cast<unsigned char>(line[2])==191)line.erase(0,3);if(!handleCommand(line,p))break;}
    std::cout<<"\nRDLIT session closed.\n";return 0;
}


