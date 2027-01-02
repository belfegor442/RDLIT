// RDLIT interactive console UI. Included inside the main translation unit's
// anonymous namespace; the command handlers and storage APIs remain unchanged.
struct TuiState {
    int section = 0;
    int settingsCategory = 0;
    bool workspaceFocus = false;
    bool editingCommand = false;
    bool running = true;
    std::size_t selectedPerson = 0;
    std::size_t selectedInput = 0;
    std::string explorerQuery;
    int peopleSort = 0;
    int inputSort = 0;
    std::vector<rdlit::AiChatTurn> chatHistory;
    std::vector<rdlit::AiChatTurn> interviewTranscript;
    std::string interviewPersonName;
    std::string interviewPersonId;
    bool interviewActive = false;
    bool interviewCreatePending = false;
    bool interviewAwaitingNewName = false;
    bool assistantReady = false;
    std::string command;
    std::size_t commandCursor = 0;
    std::string result;
    std::string resultTitle;
    std::size_t resultScroll = 0;
    std::vector<rdlit::PersonRecord> people;
    std::vector<rdlit::RawInputRecord> inputs;
    std::size_t rawFiles = 0;
    bool aiReady = false;
    std::string metricsError;
    std::vector<std::string> recentActivity;
    std::string notification;
    bool modalOpen = false;
    std::string modalTitle;
    std::vector<std::string> modalLines;
};

constexpr const char* kTuiSections[] = {
    "Overview", "Contacts", "Raw Inputs", "Review Queue",
    "Raw Data", "Local Model", "Storage", "Help", "Interview", "Settings", "Exit"
};
constexpr int kTuiSectionCount = 11;

std::vector<std::size_t> tuiVisiblePeople(const TuiState& state) {
    std::vector<std::size_t> visible;
    const std::string query = lower(trim(state.explorerQuery));
    for (std::size_t i = 0; i < state.people.size(); ++i) {
        const auto& person = state.people[i];
        const std::string searchable = lower(
            person.id + " " + person.name + " " + person.email + " " +
            person.notes + " " + person.createdUtc + " " + person.updatedUtc);
        if (query.empty() || searchable.find(query) != std::string::npos)
            visible.push_back(i);
    }
    const int mode = ((state.peopleSort % 4) + 4) % 4;
    std::stable_sort(visible.begin(), visible.end(), [&](std::size_t left, std::size_t right) {
        const auto& a = state.people[left];
        const auto& b = state.people[right];
        switch (mode) {
        case 0: return lower(a.name) < lower(b.name);
        case 1: return lower(a.name) > lower(b.name);
        case 2: return a.updatedUtc > b.updatedUtc;
        default: return a.id < b.id;
        }
    });
    return visible;
}

std::vector<std::size_t> tuiVisibleInputs(const TuiState& state) {
    std::vector<std::size_t> visible;
    const std::string query = lower(trim(state.explorerQuery));
    for (std::size_t i = 0; i < state.inputs.size(); ++i) {
        const auto& input = state.inputs[i];
        const std::string searchable = lower(
            input.id + " " + input.kind + " " + input.source + " " +
            input.receivedUtc + " " + input.originalFile + " " +
            input.processingState + " " + std::to_string(input.originalBytes));
        if (query.empty() || searchable.find(query) != std::string::npos)
            visible.push_back(i);
    }
    const int mode = ((state.inputSort % 4) + 4) % 4;
    std::stable_sort(visible.begin(), visible.end(), [&](std::size_t left, std::size_t right) {
        const auto& a = state.inputs[left];
        const auto& b = state.inputs[right];
        switch (mode) {
        case 0: return a.receivedUtc > b.receivedUtc;
        case 1: return a.receivedUtc < b.receivedUtc;
        case 2: return a.originalBytes > b.originalBytes;
        default:
            if (a.processingState != b.processingState)
                return a.processingState < b.processingState;
            return a.receivedUtc > b.receivedUtc;
        }
    });
    return visible;
}

const char* tuiPeopleSortLabel(int mode) {
    static constexpr const char* labels[] = {"NAME A-Z", "NAME Z-A", "RECENTLY UPDATED", "RECORD ID"};
    return labels[((mode % 4) + 4) % 4];
}

const char* tuiInputSortLabel(int mode) {
    static constexpr const char* labels[] = {"NEWEST FIRST", "OLDEST FIRST", "LARGEST FIRST", "PROCESSING STATE"};
    return labels[((mode % 4) + 4) % 4];
}

bool tuiHasInteractiveConsole() {
#ifdef _WIN32
    DWORD inputMode = 0, outputMode = 0;
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO screen{};
    return input != INVALID_HANDLE_VALUE && output != INVALID_HANDLE_VALUE &&
        input != nullptr && output != nullptr &&
        GetConsoleMode(input, &inputMode) != 0 &&
        GetConsoleMode(output, &outputMode) != 0 &&
        GetConsoleScreenBufferInfo(output, &screen) != 0 &&
        screen.srWindow.Right - screen.srWindow.Left + 1 >= 80 &&
        screen.srWindow.Bottom - screen.srWindow.Top + 1 >= 24;
#else
    return false;
#endif
}

std::size_t tuiNextUtf8(std::string_view value, std::size_t position);
int tuiCodepointWidth(std::string_view value, std::size_t position);

std::string tuiFit(std::string_view value, int columns) {
    if (columns <= 0) return {};
    std::string result;
    result.reserve(value.size() + static_cast<std::size_t>(columns));
    int used = 0;
    for (std::size_t i = 0; i < value.size() && used < columns;) {
        const unsigned char c = static_cast<unsigned char>(value[i]);
        if (c == '\t') {
            const int spaces = std::min(4, columns - used);
            result.append(static_cast<std::size_t>(spaces), ' ');
            used += spaces;
            ++i;
            continue;
        }
        if (c < 0x20 || c == 0x7F) {
            ++i;
            continue;
        }

        const std::size_t next = tuiNextUtf8(value, i);
        const int cellWidth = tuiCodepointWidth(value, i);
        if (cellWidth > columns - used) break;
        result.append(value.substr(i, next - i));
        used += cellWidth;
        i = next;
    }
    if (used < columns) result.append(static_cast<std::size_t>(columns - used), ' ');
    return result;
}

std::string tuiStripAnsi(std::string_view input) {
    std::string output;
    output.reserve(input.size());
    for (std::size_t i = 0; i < input.size();) {
        if (static_cast<unsigned char>(input[i]) == 0x1B && i + 1 < input.size() && input[i + 1] == '[') {
            i += 2;
            while (i < input.size()) {
                const unsigned char c = static_cast<unsigned char>(input[i++]);
                if (c >= 0x40 && c <= 0x7E) break;
            }
        } else {
            output.push_back(input[i++]);
        }
    }
    return output;
}

int tuiCodepointWidth(std::string_view value, std::size_t position) {
    if (position >= value.size()) return 0;

    const unsigned char first = static_cast<unsigned char>(value[position]);
    unsigned int codepoint = first;
    std::size_t bytes = 1;

    if ((first & 0xE0) == 0xC0 && position + 1 < value.size()) {
        codepoint = first & 0x1F;
        bytes = 2;
    } else if ((first & 0xF0) == 0xE0 && position + 2 < value.size()) {
        codepoint = first & 0x0F;
        bytes = 3;
    } else if ((first & 0xF8) == 0xF0 && position + 3 < value.size()) {
        codepoint = first & 0x07;
        bytes = 4;
    }

    for (std::size_t i = 1; i < bytes; ++i) {
        const unsigned char continuation = static_cast<unsigned char>(value[position + i]);
        if ((continuation & 0xC0) != 0x80) return 1;
        codepoint = (codepoint << 6) | (continuation & 0x3F);
    }

    // Combining marks occupy no additional terminal cell.
    if ((codepoint >= 0x0300 && codepoint <= 0x036F) ||
        (codepoint >= 0x1AB0 && codepoint <= 0x1AFF) ||
        (codepoint >= 0x1DC0 && codepoint <= 0x1DFF) ||
        (codepoint >= 0x20D0 && codepoint <= 0x20FF) ||
        (codepoint >= 0xFE20 && codepoint <= 0xFE2F)) return 0;

    // Common East Asian full-width characters and emoji occupy two cells.
    if (codepoint >= 0x1100 &&
        (codepoint <= 0x115F || codepoint == 0x2329 || codepoint == 0x232A ||
         (codepoint >= 0x2E80 && codepoint <= 0xA4CF && codepoint != 0x303F) ||
         (codepoint >= 0xAC00 && codepoint <= 0xD7A3) ||
         (codepoint >= 0xF900 && codepoint <= 0xFAFF) ||
         (codepoint >= 0xFE10 && codepoint <= 0xFE19) ||
         (codepoint >= 0xFE30 && codepoint <= 0xFE6F) ||
         (codepoint >= 0xFF00 && codepoint <= 0xFF60) ||
         (codepoint >= 0xFFE0 && codepoint <= 0xFFE6) ||
         (codepoint >= 0x1F300 && codepoint <= 0x1FAFF) ||
         (codepoint >= 0x20000 && codepoint <= 0x3FFFD))) return 2;

    return 1;
}

int tuiColumns(std::string_view value) {
    int columns = 0;
    for (std::size_t i = 0; i < value.size();) {
        if (value[i] == '\t') {
            columns += 4;
            ++i;
            continue;
        }
        columns += tuiCodepointWidth(value, i);
        i = tuiNextUtf8(value, i);
    }
    return columns;
}

void tuiAppendWide(std::string& output, wchar_t character, wchar_t& pendingHighSurrogate) {
#ifdef _WIN32
    std::wstring units;
    if (pendingHighSurrogate != 0) {
        if (character >= 0xDC00 && character <= 0xDFFF) {
            units.push_back(pendingHighSurrogate);
            units.push_back(character);
            pendingHighSurrogate = 0;
        } else {
            pendingHighSurrogate = 0;
        }
    }
    if (units.empty()) {
        if (character >= 0xD800 && character <= 0xDBFF) {
            pendingHighSurrogate = character;
            return;
        }
        if (character >= 0xDC00 && character <= 0xDFFF) return;
        units.push_back(character);
    }
    char encoded[4]{};
    const int count = WideCharToMultiByte(CP_UTF8, 0, units.data(),
        static_cast<int>(units.size()), encoded, static_cast<int>(sizeof(encoded)), nullptr, nullptr);
    if (count > 0) output.append(encoded, static_cast<std::size_t>(count));
#else
    (void)output; (void)character; (void)pendingHighSurrogate;
#endif
}

std::size_t tuiPreviousUtf8(std::string_view value, std::size_t position) {
    position = std::min(position, value.size());
    if (position == 0) return 0;
    std::size_t start = position - 1;
    while (start > 0 && (static_cast<unsigned char>(value[start]) & 0xC0) == 0x80) --start;
    return start;
}

std::size_t tuiNextUtf8(std::string_view value, std::size_t position) {
    position = std::min(position, value.size());
    if (position >= value.size()) return value.size();
    std::size_t next = position + 1;
    while (next < value.size() && (static_cast<unsigned char>(value[next]) & 0xC0) == 0x80) ++next;
    return next;
}

void tuiEraseLastUtf8(std::string& value) {
    value.erase(tuiPreviousUtf8(value, value.size()));
}

std::vector<std::string> tuiLines(std::string_view input, int width) {
    std::vector<std::string> lines;
    if (width <= 0) return lines;

    std::istringstream stream{std::string(input)};
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) {
            lines.emplace_back();
            continue;
        }

        // Preserve the original spacing: command output uses indentation and
        // aligned columns, so tokenizing with operator>> silently corrupted it.
        std::string current;
        std::size_t position = 0;
        while (position < line.size()) {
            const std::size_t tokenStart = position;
            const bool whitespace = std::isspace(static_cast<unsigned char>(line[position])) != 0;
            while (position < line.size() &&
                   (std::isspace(static_cast<unsigned char>(line[position])) != 0) == whitespace) {
                ++position;
            }
            const std::string token = line.substr(tokenStart, position - tokenStart);
            const int tokenWidth = tuiColumns(token);

            if (whitespace) {
                if (current.empty()) {
                    // Keep indentation, but never let it consume the full row.
                    const int keep = std::min(tokenWidth, width - 1);
                    if (keep > 0) current.assign(token.substr(0, static_cast<std::size_t>(keep)));
                } else if (tuiColumns(current) + tokenWidth <= width) {
                    current += token;
                } else {
                    lines.push_back(current);
                    current.clear();
                }
                continue;
            }

            if (tuiColumns(current) + tokenWidth <= width) {
                current += token;
                continue;
            }
            if (!current.empty()) {
                lines.push_back(current);
                current.clear();
            }

            // A single identifier/path can exceed the viewport. Split only
            // that token at UTF-8 code-point boundaries instead of clipping it.
            std::size_t chunkStart = 0;
            int chunkColumns = 0;
            for (std::size_t i = 0; i < token.size();) {
                const std::size_t next = tuiNextUtf8(token, i);
                const int characterWidth = tuiCodepointWidth(token, i);
                if (chunkColumns > 0 && chunkColumns + characterWidth > width) {
                    lines.push_back(token.substr(chunkStart, i - chunkStart));
                    chunkStart = i;
                    chunkColumns = 0;
                }
                i = next;
                chunkColumns += characterWidth;
            }
            if (chunkStart < token.size()) current = token.substr(chunkStart);
        }
        if (!current.empty()) lines.push_back(current);
    }
    return lines;
}

void tuiPut(int row, int column, std::string_view value, int width, Tone tone = Tone::primary, bool selected = false) {
    std::cout << "\x1b[" << row << ';' << column << 'H';
    const std::string fitted = tuiFit(value, width);
    if (selected) std::cout << "\x1b[30;102m" << fitted << "\x1b[0m";
    else std::cout << g_terminal.paint(tone, fitted);
}

void tuiBox(int x, int y, int width, int height, std::string_view title = {}) {
    if (width < 3 || height < 2) return;
    std::string horizontal;
    horizontal.reserve(static_cast<std::size_t>(width - 2) * 3);
    for (int column = 0; column < width - 2; ++column) horizontal += "═";
    tuiPut(y, x, "╔" + horizontal + "╗", width, Tone::muted);
    for (int row = 1; row < height - 1; ++row) {
        tuiPut(y + row, x, "║", 1, Tone::muted);
        tuiPut(y + row, x + width - 1, "║", 1, Tone::muted);
    }
    tuiPut(y + height - 1, x, "╚" + horizontal + "╝", width, Tone::muted);
    if (!title.empty() && width > 8) {
        const std::string caption = " " + std::string(title) + " ";
        tuiPut(y, x + 2, caption, std::min(static_cast<int>(caption.size()), width - 4), Tone::primary);
    }
}

void tuiRefresh(TuiState& state, const RuntimePaths& paths) {
    state.metricsError.clear();
    state.people = rdlit::listPeople(paths.storage.persons, state.metricsError);
    std::string inputError;
    state.inputs = rdlit::listRawInputs(paths.storage.rawInbox, inputError);
    if (state.metricsError.empty()) state.metricsError = inputError;
    state.rawFiles = rdlit::countFiles(paths.storage.rawData);
    state.aiReady = paths.aiEnabled && paths.aiBackend == "ollama" &&
        rdlit::isLocalOllamaAvailable(paths.aiModel);
    state.assistantReady = paths.aiEnabled && paths.aiBackend == "ollama" &&
        rdlit::isLocalOllamaAvailable(paths.assistantModel);
    const auto visiblePeople = tuiVisiblePeople(state);
    const auto visibleInputs = tuiVisibleInputs(state);
    if (state.selectedPerson >= visiblePeople.size()) state.selectedPerson = visiblePeople.empty() ? 0 : visiblePeople.size() - 1;
    if (state.selectedInput >= visibleInputs.size()) state.selectedInput = visibleInputs.empty() ? 0 : visibleInputs.size() - 1;
}

void tuiStartInterview(TuiState& state) {
    state.interviewActive = true;
    state.interviewCreatePending = false;
    state.interviewAwaitingNewName = false;
    state.interviewPersonName.clear();
    state.interviewPersonId.clear();
    state.interviewTranscript.clear();
    state.chatHistory.clear();
    state.chatHistory.push_back({"assistant",
        "¿Sobre qué persona quieres que te haga preguntas para completar su expediente? "
        "Escribe el nombre exacto de un contacto existente o «nuevo: Nombre Apellidos» para crear uno al finalizar."});
    state.result.clear();
    state.resultTitle.clear();
    state.resultScroll = 0;
    state.command.clear();
    state.commandCursor = 0;
    state.editingCommand = false;
    state.workspaceFocus = false;
    state.notification = "Interview ready";
}

void tuiCancelInterview(TuiState& state) {
    state.interviewActive = false;
    state.interviewCreatePending = false;
    state.interviewAwaitingNewName = false;
    state.interviewPersonName.clear();
    state.interviewPersonId.clear();
    state.interviewTranscript.clear();
    state.chatHistory.clear();
    state.command.clear();
    state.commandCursor = 0;
    state.editingCommand = false;
    state.resultTitle = "INTERVIEW CANCELLED";
    state.result = "Interview cancelled. No answers were saved and no new contact was created.";
    state.resultScroll = 0;
    state.notification = "Interview cancelled";
}

void tuiTrimChatHistory(TuiState& state) {
    while (state.chatHistory.size() > 12) state.chatHistory.erase(state.chatHistory.begin());
}

bool tuiInterviewQuestion(TuiState& state, RuntimePaths& paths,
    const std::string& instruction, const std::vector<rdlit::AiChatTurn>& history) {
    if (!paths.aiEnabled || paths.aiBackend != "ollama" || !state.assistantReady) {
        state.chatHistory.push_back({"assistant",
            "[ASSISTANT UNAVAILABLE] The local interview model is not connected. "
            "Check :model and the assistant model in config/rdlit.toml."});
        state.notification = "Interview model unavailable";
        tuiTrimChatHistory(state);
        return false;
    }

    const std::string context = buildRdlitInterviewContext(
        paths, state.interviewPersonName, state.interviewPersonId);
    const auto answer = rdlit::generateInterviewQuestion(
        paths.assistantModel, context, history, instruction);
    if (!answer.ok) {
        state.chatHistory.push_back({"assistant", "[INTERVIEW ERROR] " + answer.error});
        state.notification = "Interview request failed";
        tuiTrimChatHistory(state);
        return false;
    }
    const auto questionMarks = static_cast<std::size_t>(
        std::count(answer.response.begin(), answer.response.end(), '?'));
    if (questionMarks != 1) {
        state.chatHistory.push_back({"assistant",
            "[INTERVIEW FORMAT ERROR] The model did not return exactly one question. "
            "Type :retry to repeat the last question."});
        state.notification = "Interview question format rejected";
        tuiTrimChatHistory(state);
        return false;
    }

    state.chatHistory.push_back({"assistant", answer.response});
    state.interviewTranscript.push_back({"assistant", answer.response});
    state.notification = "RDLIT asked a question";
    tuiTrimChatHistory(state);
    return true;
}

bool tuiSelectInterviewSubject(TuiState& state, RuntimePaths& paths, const std::string& selection) {
    const std::string chosen = trim(selection);
    if (chosen.empty()) {
        state.chatHistory.push_back({"assistant", "Indica el nombre de un contacto o escribe «nuevo: Nombre Apellidos»."});
        return false;
    }

    const std::string lowered = lower(chosen);
    constexpr std::string_view createPrefix = "nuevo:";
    if (state.interviewAwaitingNewName || lowered.rfind(createPrefix, 0) == 0) {
        const std::string name = state.interviewAwaitingNewName
            ? chosen : trim(chosen.substr(createPrefix.size()));
        if (name.empty()) {
            state.interviewAwaitingNewName = true;
            state.chatHistory.push_back({"assistant", "¿Qué nombre completo tendrá el nuevo expediente? Escribe el nombre ahora."});
            return false;
        }
        const auto duplicate = std::find_if(state.people.begin(), state.people.end(),
            [&](const auto& person) { return lower(person.name) == lower(name); });
        if (duplicate != state.people.end()) {
            state.interviewPersonName = duplicate->name;
            state.interviewPersonId = duplicate->id;
            state.interviewCreatePending = false;
        } else {
            state.interviewPersonName = name;
            state.interviewPersonId.clear();
            state.interviewCreatePending = true;
        }
        state.interviewAwaitingNewName = false;
    } else {
        std::vector<const rdlit::PersonRecord*> matches;
        for (const auto& person : state.people) {
            if (lower(person.id) == lowered || lower(person.name) == lowered)
                matches.push_back(&person);
        }
        if (matches.size() != 1) {
            if (matches.empty()) {
                state.chatHistory.push_back({"assistant",
                    "No encuentro ese contacto. Comprueba el nombre o ID, o escribe «nuevo: Nombre Apellidos» para iniciar un expediente nuevo."});
            } else {
                std::string choices = "Hay varios expedientes con ese nombre. Indica uno de estos ID: ";
                for (std::size_t i = 0; i < matches.size(); ++i) {
                    if (i) choices += ", ";
                    choices += matches[i]->id;
                }
                state.chatHistory.push_back({"assistant", std::move(choices)});
            }
            return false;
        }
        state.interviewPersonName = matches.front()->name;
        state.interviewPersonId = matches.front()->id;
        state.interviewCreatePending = false;
    }

    state.chatHistory.push_back({"user", "Interview subject: " + state.interviewPersonName});
    const auto history = state.chatHistory;
    const std::string instruction =
        "Start the interview now for the contact named '" + state.interviewPersonName +
        "'. Review the supplied existing dossier and ask the single most useful first question "
        "about information that is missing or worth clarifying. Do not ask for the person's name again.";
    return tuiInterviewQuestion(state, paths, instruction, history);
}

void tuiFinishInterview(TuiState& state, RuntimePaths& paths) {
    const bool hasAnswers = std::any_of(state.interviewTranscript.begin(), state.interviewTranscript.end(),
        [](const auto& turn) { return turn.role == "user"; });
    if (!hasAnswers) {
        state.chatHistory.push_back({"assistant", "Todavía no has respondido ninguna pregunta. La entrevista sigue abierta; usa :cancel para descartarla."});
        state.notification = "No interview answers to save";
        return;
    }

    std::ostringstream captured;
    auto* previous = std::cout.rdbuf(captured.rdbuf());
    try {
        bool contactReady = true;
        if (state.interviewCreatePending) {
            const auto created = rdlit::createPerson(
                paths.storage.persons, state.interviewPersonName, {}, {});
            if (!created.ok) {
                std::cout << "[INTERVIEW NOT SAVED] New contact creation failed: "
                          << created.message << "\n";
                contactReady = false;
            } else {
                state.interviewPersonId = created.person.id;
                std::cout << "[CONTACT CREATED] " << created.person.name
                          << " | " << created.person.id << "\n";
            }
        }

        if (contactReady) {
            std::ostringstream transcript;
            transcript << "RDLIT CONTACT INTERVIEW\n"
                       << "SUBJECT: " << state.interviewPersonName << "\n"
                       << "RECORD ID: " << (state.interviewPersonId.empty()
                            ? "not supplied" : state.interviewPersonId) << "\n\n";
            for (const auto& turn : state.interviewTranscript) {
                if (turn.role == "assistant") {
                    transcript << "RDLIT QUESTION: " << turn.content << "\n";
                } else {
                    transcript << "USER ANSWER: " << state.interviewPersonName << ": "
                               << turn.content << "\n";
                }
            }

            const auto raw = rdlit::captureRawText(paths.storage.rawInbox, transcript.str());
            reportCapture(raw, paths);
        }
    } catch (const std::exception& error) {
        std::cout << "[INTERVIEW ERROR] " << error.what() << "\n";
    } catch (...) {
        std::cout << "[INTERVIEW ERROR] Unexpected failure while saving the interview.\n";
    }
    std::cout.rdbuf(previous);

    state.result = tuiStripAnsi(captured.str());
    state.resultTitle = "INTERVIEW DELIVERY";
    state.interviewActive = false;
    state.interviewCreatePending = false;
    state.interviewAwaitingNewName = false;
    state.notification = "Interview finished";
    state.command.clear();
    state.commandCursor = 0;
    state.editingCommand = false;
    state.resultScroll = 0;
    tuiRefresh(state, paths);
}

void tuiInterviewReply(TuiState& state, RuntimePaths& paths, const std::string& answer) {
    const std::string clean = trim(answer);
    if (clean.empty()) return;
    const std::string command = lower(clean);
    if (command == ":cancel" || command == "cancel") {
        tuiCancelInterview(state);
        return;
    }
    if (command == ":finish" || command == "finish" || command == ":done") {
        tuiFinishInterview(state, paths);
        return;
    }
    if (command == ":retry") {
        std::vector<rdlit::AiChatTurn> history = state.chatHistory;
        if (!history.empty() && history.back().role == "assistant" &&
            (history.back().content.rfind("[INTERVIEW ERROR]", 0) == 0 ||
             history.back().content.rfind("[INTERVIEW FORMAT ERROR]", 0) == 0))
            history.pop_back();
        std::string instruction = "Start the interview and ask its first question about " +
            state.interviewPersonName + ".";
        if (!state.interviewTranscript.empty() && state.interviewTranscript.back().role == "user")
            instruction = "The last answer was: " + state.interviewTranscript.back().content +
                ". Continue the interview about " + state.interviewPersonName +
                " and ask exactly one next question.";
        tuiInterviewQuestion(state, paths, instruction, history);
        state.resultScroll = std::numeric_limits<std::size_t>::max();
        return;
    }

    state.result.clear();
    state.resultTitle.clear();
    if (state.interviewPersonName.empty()) {
        if (!tuiSelectInterviewSubject(state, paths, clean)) {
            tuiTrimChatHistory(state);
            state.resultScroll = std::numeric_limits<std::size_t>::max();
            return;
        }
        state.resultScroll = std::numeric_limits<std::size_t>::max();
        return;
    }

    std::size_t transcriptBytes = state.interviewPersonName.size() + 128;
    for (const auto& turn : state.interviewTranscript)
        transcriptBytes += turn.content.size() + 32;
    if (transcriptBytes + clean.size() + 64 > 17000) {
        state.chatHistory.push_back({"assistant",
            "La entrevista ha alcanzado el límite seguro de tamaño. Usa :finish para guardar las respuestas recogidas."});
        state.notification = "Interview size limit reached";
        tuiTrimChatHistory(state);
        return;
    }

    state.chatHistory.push_back({"user", clean});
    state.interviewTranscript.push_back({"user", clean});
    std::vector<rdlit::AiChatTurn> history = state.chatHistory;
    if (!history.empty()) history.pop_back();
    const std::string instruction =
        "INTERVIEW SUBJECT: " + state.interviewPersonName + ".\n"
        "The user's answer to the previous question is: " + clean + "\n"
        "Continue the interview. Consider the existing dossier and all previous answers. "
        "Ask exactly one next useful question, do not repeat an answered topic, and do not provide a summary.";
    tuiInterviewQuestion(state, paths, instruction, history);

    state.recentActivity.insert(state.recentActivity.begin(),
        "INTERVIEW ANSWER  " + state.interviewPersonName);
    if (state.recentActivity.size() > 6) state.recentActivity.resize(6);
    state.resultScroll = std::numeric_limits<std::size_t>::max();
    state.command.clear();
    state.commandCursor = 0;
    state.editingCommand = false;
    state.workspaceFocus = false;
    tuiRefresh(state, paths);
}

bool tuiRunCommand(TuiState& state, RuntimePaths& paths, const std::string& command) {
    const std::string normalizedCommand = lower(trim(command));
    const bool interactiveCapture = normalizedCommand == ":capture" ||
        (normalizedCommand.size() > 8 &&
         std::isspace(static_cast<unsigned char>(normalizedCommand[8])) != 0 &&
         normalizedCommand.compare(0, 8, ":capture") == 0);
    bool keepRunning = true;
    if (interactiveCapture) {
        // Multiline capture reads from stdin and must show its live prompt.
        // Leave the alternate screen while the original capture workflow runs.
        std::cout << "\x1b[?25h\x1b[?1049l" << std::flush;
        try {
            keepRunning = handleCommand(command, paths);
        } catch (const std::exception& error) {
            std::cout << "[UI ERROR] " << error.what() << "\n";
        } catch (...) {
            std::cout << "[UI ERROR] Unexpected command failure.\n";
        }
        std::cout << "\nPress any key to return to RDLIT..." << std::flush;
#ifdef _WIN32
        _getch();
#endif
        std::cout << "\x1b[?1049h\x1b[?25l" << std::flush;
        state.result = "Multiline capture finished. Its full result was displayed in the terminal.";
    } else {
        std::ostringstream captured;
        auto* previous = std::cout.rdbuf(captured.rdbuf());
        try {
            keepRunning = handleCommand(command, paths);
        } catch (const std::exception& error) {
            std::cout << "[UI ERROR] " << error.what() << "\n";
        } catch (...) {
            std::cout << "[UI ERROR] Unexpected command failure.\n";
        }
        std::cout.rdbuf(previous);
        state.result = tuiStripAnsi(captured.str());
    }
    state.resultTitle = command;
    state.resultScroll = 0;
    state.recentActivity.insert(state.recentActivity.begin(), "COMMAND  " + command);
    if (state.recentActivity.size() > 6) state.recentActivity.resize(6);
    state.notification = "Executed: " + command;
    if (!keepRunning) state.running = false;
    state.command.clear();
    state.commandCursor = 0;
    state.editingCommand = false;
    tuiRefresh(state, paths);
    return keepRunning;
}

void tuiDraw(TuiState& state, const RuntimePaths& paths) {
#ifdef _WIN32
    static bool hasFrame = false;
    static int previousWidth = 0;
    static int previousHeight = 0;
    CONSOLE_SCREEN_BUFFER_INFO info{};
    const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    int width = 100, height = 28;
    if (GetConsoleScreenBufferInfo(output, &info)) {
        width = info.srWindow.Right - info.srWindow.Left + 1;
        height = info.srWindow.Bottom - info.srWindow.Top + 1;
    }
    // The layout is designed for an 80x24 minimum. Do not fake a larger
    // viewport when the user resizes the console: that writes outside the
    // visible window and can scroll or corrupt the alternate-screen layout.
    if (width < 80 || height < 24) {
        std::cout << "\x1b[?25h\x1b[2J\x1b[H";
        tuiPut(1, 1, "RDLIT TUI requires at least 80 columns x 24 rows.", std::max(1, width), Tone::warning);
        if (height > 1)
            tuiPut(2, 1, "Resize the console to continue.", std::max(1, width), Tone::muted);
        std::cout.flush();
        return;
    }

    const bool screenChanged = !hasFrame || width != previousWidth || height != previousHeight;
    if (screenChanged) {
        std::cout << "\x1b[2J\x1b[H";
        previousWidth = width;
        previousHeight = height;
        hasFrame = true;
    }
    std::cout << "\x1b[?25l";

    // Full-width starfield backdrop: two 15-row panels joined horizontally.
    tuiBox(1, 1, width, 19);
    const std::string_view spaceArt[] = {
        R"ARTX( . . .           o  .          .   . .  +    o   *  '  +   '             .   o        o  o   .  ' * . *       .   .    ')ARTX",
        R"ARTX(        . .           o  .                    +         .     '  .    .       ':.         *               ')ARTX",
        R"ARTX(    . o      o  o o .         .:'      .-.          '      .        *   ' . .   '::._   .    * +    .            o +  ')ARTX",
        R"ARTX( '                        _.::'   \   (   )   ' . .    '         .                '._)           .      .  .  +)ARTX",
        R"ARTX(          +              (_.'      \   `-'  '       '    + . '         o .               . ':.     .             .  o)ARTX",
        R"ARTX(' *  . +    .  ' '    '             *          .  .             .-.        '  +    * + *     '::._   .    .  o         .)ARTX",
        R"ARTX(         +          o    '  '              '        .   '        ) )  .                  *     '._)    .         /)ARTX",
        R"ARTX(    '      .                  o +       o        .    '     + . '-´     +    +   '  .                     o     /  .   o)ARTX",
        R"ARTX(      * .    .  .  '  '     *        o       + '          o                +             '        '          ' *     ')ARTX",
        R"ARTX( '                                        .        *    .    +  .        +      .    + .    .  o     .-.  .       +)ARTX",
        R"ARTX(    o o   +  '      '    '  * '               .            .       . *      * .    '              . ( (              \)ARTX",
        R"ARTX( .              |                 '  ':.              .:'              '                  |   .      `-' .  *   +     \)ARTX",
        R"ARTX(       . . '  --o--        o   *       '::._      _.::'   o '  '     +        .  + * .  --o--    *            '   .    *)ARTX",
        R"ARTX(   ' '          |    . o                 '._) +  (_.'                    .  +             |           +   .             )ARTX",
        R"ARTX(       . o + .     .     +     +~~   '                   o       +  .          o    .  .     .   o *    *   o  o  . . o)ARTX",
        R"ARTX( . . .           o  .          .   . .  +    o   *  '  +   '             .   o        o  o   .  ' * . *       .   .    ')ARTX",
        R"ARTX(        . .           o  .                    +         .     '  .    .       ':.         *               ')ARTX",
        R"ARTX(    . o      o  o o .         .:'      .-.          '      .        *   ' . .   '::._   .    * +    .            o +  ')ARTX",
        R"ARTX( '                        _.::'   \   (   )   ' . .    '         .                '._)           .      .  .  +)ARTX",
        R"ARTX(          +              (_.'      \   `-'  '       '    + . '         o .               . ':.     .             .  o)ARTX",
        R"ARTX(' *  . +    .  ' '    '             *          .  .             .-.        '  +    * + *     '::._   .    .  o         .)ARTX",
        R"ARTX(         +          o    '  '              '        .   '        ) )  .                  *     '._)    .         /)ARTX",
        R"ARTX(    '      .                  o +       o        .    '     + . '-´     +    +   '  .                     o     /  .   o)ARTX",
        R"ARTX(      * .    .  .  '  '     *        o       + '          o                +             '        '          ' *     ')ARTX",
        R"ARTX( '                                        .        *    .    +  .        +      .    + .    .  o     .-.  .       +)ARTX",
        R"ARTX(    o o   +  '      '    '  * '               .            .       . *      * .    '              . ( (              \)ARTX",
        R"ARTX( .              |                 '  ':.              .:'              '                  |   .      `-' .  *   +     \)ARTX",
        R"ARTX(       . . '  --o--        o   *       '::._      _.::'   o '  '     +        .  + * .  --o--    *            '   .    *)ARTX",
        R"ARTX(   ' '          |    . o                 '._) +  (_.'                    .  +             |           +   .             )ARTX",
        R"ARTX(       . o + .     .     +     +~~   '                   o       +  .          o    .  .     .   o *    *   o  o  . . o)ARTX"
    };
    const auto splitArtCells = [](std::string_view line) {
        std::vector<std::string> cells;
        for (std::size_t pos = 0; pos < line.size();) {
            const std::size_t next = tuiNextUtf8(line, pos);
            cells.emplace_back(line.substr(pos, next - pos));
            pos = next;
        }
        return cells;
    };
    constexpr int bannerHeight = 15;
    const int bannerViewWidth = width - 4;
    for (int row = 0; row < bannerHeight; ++row) {
        auto pattern = splitArtCells(spaceArt[static_cast<std::size_t>(row)]);
        pattern.emplace_back("   ");
        const auto rightCells = splitArtCells(spaceArt[static_cast<std::size_t>(row + bannerHeight)]);
        pattern.insert(pattern.end(), rightCells.begin(), rightCells.end());

        // Stretch the supplied starfield horizontally: each original character
        // occupies two console columns, without increasing the header height.
        std::vector<std::string> widePattern;
        widePattern.reserve(pattern.size() * 2);
        for (const auto& cell : pattern) {
            widePattern.push_back(cell);
            widePattern.push_back(cell);
        }

        // Repeat the widened pattern to cover the full console width.
        std::vector<std::string> repeated;
        repeated.reserve(static_cast<std::size_t>(bannerViewWidth) + widePattern.size());
        while (repeated.size() < static_cast<std::size_t>(bannerViewWidth) + widePattern.size()) {
            repeated.insert(repeated.end(), widePattern.begin(), widePattern.end());
            repeated.insert(repeated.end(), 4, " ");
        }
        const std::size_t offset = (repeated.size() - static_cast<std::size_t>(bannerViewWidth)) / 2;
        std::string skyLine;
        for (std::size_t column = offset;
             column < offset + static_cast<std::size_t>(bannerViewWidth); ++column)
            skyLine += repeated[column];
        tuiPut(2 + row, 2, skyLine, bannerViewWidth, Tone::muted);
    }

    const std::string_view logo[] = {
        " /$$$$$$$  /$$$$$$$  /$$       /$$$$$$ /$$$$$$$$",
        "| $$__  $$| $$__  $$| $$      |_  $$_/|__  $$__/",
        "| $$  \\ $$| $$  \\ $$| $$        | $$     | $$   ",
        "| $$$$$$$/| $$  | $$| $$        | $$     | $$   ",
        "| $$__  $$| $$  | $$| $$        | $$     | $$   ",
        "| $$  \\ $$| $$  | $$| $$        | $$     | $$   ",
        "| $$  | $$| $$$$$$$/| $$$$$$$$ /$$$$$$   | $$   ",
        "|__/  |__/|_______/ |________/|______/   |__/    "
    };
    int logoWidth = 0;
    for (std::size_t i = 0; i < sizeof(logo) / sizeof(logo[0]); ++i)
        logoWidth = std::max(logoWidth, tuiColumns(logo[i]));
    const int logoX = std::max(2, 1 + (width - logoWidth) / 2);
    const int logoY = 5;
    for (std::size_t i = 0; i < sizeof(logo) / sizeof(logo[0]); ++i)
        tuiPut(logoY + static_cast<int>(i), logoX, logo[i], logoWidth, Tone::primary);

    const std::string headerStatus = state.notification.empty()
        ? "LOCAL-FIRST WORKSPACE  /  C++20  /  WINDOWS CONSOLE"
        : "NOTICE  /  " + state.notification;
    tuiPut(18, 3, headerStatus, width - 6, state.notification.empty() ? Tone::muted : Tone::warning);

    const int contentY = 20;
    const int footerY = height - 3;
    const int contentHeight = footerY - contentY;
    const int leftWidth = std::max(20, std::min(24, width / 6));
    const bool showRightPanel = width >= 112 && (state.section != 0 || width >= 150);
    const int rightWidth = showRightPanel ? std::max(26, std::min(32, width / 4)) : 0;
    const int centerWidth = width - leftWidth - (showRightPanel ? rightWidth + 2 : 2);
    const int centerX = leftWidth + 2;
    const int rightX = centerX + centerWidth + 1;

    tuiBox(1, contentY, leftWidth, contentHeight, state.workspaceFocus ? "NAVIGATION" : "NAVIGATION *");
    tuiBox(centerX, contentY, centerWidth, contentHeight,
        state.workspaceFocus ? kTuiSections[state.section] : (std::string(kTuiSections[state.section]) + " *"));
    const int statusHeight = std::max(7, contentHeight / 2);
    if (showRightPanel) {
        tuiBox(rightX, contentY, rightWidth, statusHeight, "SYSTEM STATUS");
        tuiBox(rightX, contentY + statusHeight, rightWidth, contentHeight - statusHeight, "QUICK ACTIONS");
    }

    // Repaint panel interiors without clearing the whole terminal. This removes
    // stale text from longer previous frames while keeping updates flicker-free.
    for (int panelRow = contentY + 1; panelRow < contentY + contentHeight - 1; ++panelRow) {
        tuiPut(panelRow, 2, "", leftWidth - 2, Tone::primary);
        tuiPut(panelRow, centerX + 1, "", centerWidth - 2, Tone::primary);
        if (showRightPanel) {
            if (panelRow < contentY + statusHeight - 1)
                tuiPut(panelRow, rightX + 1, "", rightWidth - 2, Tone::primary);
            else if (panelRow > contentY + statusHeight)
                tuiPut(panelRow, rightX + 1, "", rightWidth - 2, Tone::primary);
        }
    }

    for (int i = 0; i < kTuiSectionCount; ++i) {
        const int row = contentY + 2 + i;
        if (row >= contentY + contentHeight - 2) break;
        std::string label = (i == state.section ? "> " : "  ") + std::string(kTuiSections[i]);
        tuiPut(row, 2, label, leftWidth - 2, i == state.section ? Tone::primary : Tone::muted,
            i == state.section && !state.workspaceFocus);
    }
    tuiPut(contentY + contentHeight - 2, 2, "TAB: switch focus", leftWidth - 2, Tone::muted);

    std::vector<std::string> lines;
    std::string title = kTuiSections[state.section];
    if (!state.result.empty()) {
        title = "COMMAND RESULT";
        lines.push_back("> " + state.resultTitle);
        lines.emplace_back();
        auto resultLines = tuiLines(state.result, std::max(12, centerWidth - 5));
        lines.insert(lines.end(), resultLines.begin(), resultLines.end());
    } else {
        switch (state.section) {
        case 0: {
            const int dashboardWidth = std::max(12, centerWidth - 4);
            const bool twoColumns = dashboardWidth >= 76;
            const int panelGap = 2;
            const int leftPanelWidth = twoColumns ? (dashboardWidth - panelGap) / 2 : dashboardWidth;
            const int rightPanelWidth = twoColumns ? dashboardWidth - leftPanelWidth - panelGap : dashboardWidth;
            const std::size_t maxRecords = std::max({
                state.people.size(), state.inputs.size(), state.rawFiles, std::size_t{1}});

            const auto volumeBar = [maxRecords](std::size_t count, int cells) {
                const std::size_t barWidth = static_cast<std::size_t>(std::max(3, cells));
                const std::size_t filled = count == 0 ? 0 :
                    std::min(barWidth, std::max<std::size_t>(1, (count * barWidth) / maxRecords));
                std::string bar = "[";
                for (std::size_t cell = 0; cell < barWidth; ++cell)
                    bar += cell < filled ? "█" : "░";
                return bar + "]";
            };
            const auto progressBar = [](std::size_t value, std::size_t total, int cells) {
                if (total == 0) return std::string("[N/A]");
                const std::size_t barWidth = static_cast<std::size_t>(std::max(3, cells));
                const std::size_t filled = std::min(barWidth, (value * barWidth) / total);
                std::string bar = "[";
                bar.append(filled, '=');
                if (filled < barWidth) {
                    bar += ">";
                    bar.append(barWidth - filled - 1, ' ');
                }
                return bar + "]";
            };
            const auto stateCount = [&state](std::string_view wanted) {
                return static_cast<std::size_t>(std::count_if(
                    state.inputs.begin(), state.inputs.end(),
                    [wanted](const auto& input) { return input.processingState == wanted; }));
            };
            const std::size_t pending = stateCount("pending");
            const std::size_t processing = stateCount("processing");
            const std::size_t completed = stateCount("completed");
            const std::size_t review = stateCount("needs_review");
            const std::size_t failed = stateCount("failed");
            const std::size_t totalInputs = state.inputs.size();

            std::vector<const rdlit::PersonRecord*> updatedPeople;
            updatedPeople.reserve(state.people.size());
            for (const auto& person : state.people) updatedPeople.push_back(&person);
            std::sort(updatedPeople.begin(), updatedPeople.end(),
                [](const auto* left, const auto* right) {
                    return left->updatedUtc > right->updatedUtc;
                });

            const auto makePanel = [](int panelWidth, std::string panelTitle,
                std::vector<std::string> body, std::size_t bodyRows) {
                const int innerWidth = std::max(8, panelWidth - 2);
                std::string label = " " + panelTitle + " ";
                if (tuiColumns(label) > innerWidth)
                    label = " " + tuiFit(panelTitle, std::max(1, innerWidth - 2));
                const int filler = std::max(0, innerWidth - tuiColumns(label));
                std::string top = "╔" + label;
                for (int i = 0; i < filler; ++i) top += "═";
                top += "╗";
                std::vector<std::string> result;
                result.reserve(bodyRows + 2);
                result.push_back(std::move(top));
                if (body.size() > bodyRows) body.resize(bodyRows);
                while (body.size() < bodyRows) body.emplace_back();
                for (const auto& item : body)
                    result.push_back("║ " + tuiFit(item, std::max(1, panelWidth - 4)) + " ║");
                std::string bottom = "╚";
                for (int i = 0; i < innerWidth; ++i) bottom += "═";
                bottom += "╝";
                result.push_back(std::move(bottom));
                return result;
            };
            const auto joinPanels = [panelGap](const std::vector<std::string>& left,
                const std::vector<std::string>& right) {
                std::vector<std::string> joined;
                const std::size_t rows = std::max(left.size(), right.size());
                for (std::size_t i = 0; i < rows; ++i) {
                    const std::string leftLine = i < left.size() ? left[i] : std::string();
                    const std::string rightLine = i < right.size() ? right[i] : std::string();
                    joined.push_back(leftLine + std::string(static_cast<std::size_t>(panelGap), ' ') + rightLine);
                }
                return joined;
            };
            const auto volumeLine = [&volumeBar](int panelWidth, std::string label, std::size_t count) {
                const int inner = std::max(8, panelWidth - 4);

                const std::string number = std::to_string(count);
                const int cells = std::max(3, std::min(20,
                    inner - static_cast<int>(label.size()) - static_cast<int>(number.size()) - 4));
                return label + " " + number + " " + volumeBar(count, cells);
            };
            const auto stateLine = [&progressBar,totalInputs](int panelWidth,
                std::string label, std::size_t count) {
                const int inner = std::max(8, panelWidth - 4);
                const std::string number = std::to_string(count);
                const int cells = std::max(3, std::min(20,
                    inner - static_cast<int>(label.size()) - static_cast<int>(number.size()) - 4));
                return label + " " + number + " " + progressBar(count, totalInputs, cells);
            };

            std::vector<std::string> inventory = {
                volumeLine(leftPanelWidth, "CONTACTS", state.people.size()),
                volumeLine(leftPanelWidth, "RAW INPUTS", totalInputs),
                volumeLine(leftPanelWidth, "RAW FILES", state.rawFiles),
                "STORAGE   " + std::string(paths.storageState.ok ? "READY" : "UNAVAILABLE"),
                "MODEL     " + std::string(state.aiReady ? "READY" : "NOT CONNECTED")
            };
            std::vector<std::string> pipeline = {
                stateLine(rightPanelWidth, "PENDING", pending),
                stateLine(rightPanelWidth, "PROCESSING", processing),
                stateLine(rightPanelWidth, "COMPLETED", completed),
                stateLine(rightPanelWidth, "NEEDS REVIEW", review),
                stateLine(rightPanelWidth, "FAILED", failed)
            };

            std::vector<std::string> latestInputs;
            const int inputInner = std::max(8, (twoColumns ? leftPanelWidth : dashboardWidth) - 4);
            const int idWidth = std::max(8, std::min(16, inputInner / 3));
            const int stateWidth = std::max(7, std::min(12, inputInner / 4));
            latestInputs.push_back("RECORD ID   STATE   ORIGINAL SIZE");
            if (state.inputs.empty()) {
                latestInputs.push_back("No captured inputs yet.");
                latestInputs.push_back("Use F3 or :capture to add one.");
            } else {
                const std::size_t count = std::min<std::size_t>(3, state.inputs.size());
                for (std::size_t i = 0; i < count; ++i) {
                    const auto& input = state.inputs[i];
                    latestInputs.push_back(tuiFit(input.id, idWidth) + " " +
                        tuiFit(input.processingState, stateWidth) + " " +
                        std::to_string(input.originalBytes) + " B");
                }
            }

            std::vector<std::string> recentContacts;
            const int contactPanelWidth = twoColumns ? rightPanelWidth : dashboardWidth;
            const int contactInner = std::max(8, contactPanelWidth - 4);
            const int nameWidth = std::max(8, contactInner / 2);
            const int dateWidth = std::max(8, contactInner - nameWidth - 1);
            recentContacts.push_back("PROFILE   LAST UPDATED (UTC)");
            if (updatedPeople.empty()) {
                recentContacts.push_back("No contact profiles yet.");
                recentContacts.push_back("Use :person create to add one.");
            } else {
                const std::size_t count = std::min<std::size_t>(3, updatedPeople.size());
                for (std::size_t i = 0; i < count; ++i) {
                    const auto& person = *updatedPeople[i];
                    recentContacts.push_back(tuiFit(person.name, nameWidth) + " " +
                        tuiFit(person.updatedUtc.empty() ? "UNKNOWN" : person.updatedUtc, dateWidth));
                }
            }

            std::vector<std::string> sessionActivity;
            if (state.recentActivity.empty()) sessionActivity.push_back("No commands recorded in this session.");
            else {
                const std::size_t count = std::min<std::size_t>(4, state.recentActivity.size());
                for (std::size_t i = 0; i < count; ++i)
                    sessionActivity.push_back(state.recentActivity[i]);
            }
            while (sessionActivity.size() < 4) sessionActivity.emplace_back();
            if (!state.metricsError.empty())
                sessionActivity[3] = "DATA WARNING  /  " + state.metricsError;

            const auto inventoryPanel = makePanel(leftPanelWidth, "WORKSPACE INVENTORY", inventory, 5);
            const auto pipelinePanel = makePanel(rightPanelWidth, "INTAKE PIPELINE", pipeline, 5);
            const auto inputsPanel = makePanel(leftPanelWidth, "LATEST RAW INPUTS", latestInputs, 4);
            const auto contactsPanel = makePanel(rightPanelWidth, "RECENT CONTACT UPDATES", recentContacts, 4);
            const auto activityPanel = makePanel(dashboardWidth, "SESSION ACTIVITY", sessionActivity, 4);

            lines.clear();
            lines.push_back("LOCAL WORKSPACE  /  OPERATIONAL SNAPSHOT");
            lines.emplace_back();
            if (twoColumns) {
                const auto topPanels = joinPanels(inventoryPanel, pipelinePanel);
                lines.insert(lines.end(), topPanels.begin(), topPanels.end());
                lines.emplace_back();
                const auto lowerPanels = joinPanels(inputsPanel, contactsPanel);
                lines.insert(lines.end(), lowerPanels.begin(), lowerPanels.end());
            } else {
                const auto appendPanel = [&lines](const std::vector<std::string>& panel) {
                    lines.insert(lines.end(), panel.begin(), panel.end());
                    lines.emplace_back();
                };
                appendPanel(inventoryPanel);
                appendPanel(pipelinePanel);
                appendPanel(inputsPanel);
                appendPanel(contactsPanel);
            }
            lines.emplace_back();
            lines.insert(lines.end(), activityPanel.begin(), activityPanel.end());
            break;
        }
        case 1: {
            const auto visible = tuiVisiblePeople(state);
            const int innerWidth = std::max(12, centerWidth - 4);
            const int nameWidth = std::max(8, std::min(28, innerWidth / 4));
            const int emailWidth = std::max(8, std::min(28, innerWidth / 4));
            const int idWidth = std::max(8, std::min(16, innerWidth / 5));
            const int dateWidth = std::max(5, innerWidth - nameWidth - emailWidth - idWidth - 3);
            lines = {
                "CONTACT EXPLORER  /  ADVANCED RECORD TABLE",
                "F2 filter across name, email, notes and ID. F4 changes sort order.",
                "FILTER: " + (state.explorerQuery.empty() ? std::string("ALL CONTACTS") : state.explorerQuery),
                "SORT: " + std::string(tuiPeopleSortLabel(state.peopleSort)) +
                    "    MATCHES: " + std::to_string(visible.size()) + " / " + std::to_string(state.people.size()),
                tuiFit("NAME", nameWidth) + " " + tuiFit("EMAIL", emailWidth) + " " +
                    tuiFit("UPDATED UTC", dateWidth) + " " + tuiFit("RECORD ID", idWidth)
            };
            if (visible.empty()) {
                lines.push_back(state.people.empty() ? "No contacts stored." : "No contacts match this filter.");
            } else {
                const std::size_t pageRows = static_cast<std::size_t>(std::max(3, contentHeight - 10));
                const std::size_t first = state.selectedPerson >= pageRows
                    ? state.selectedPerson - pageRows + 1 : 0;
                for (std::size_t rowIndex = first;
                     rowIndex < visible.size() && rowIndex < first + pageRows; ++rowIndex) {
                    const auto& person = state.people[visible[rowIndex]];
                    const std::string row = (rowIndex == state.selectedPerson ? "> " : "  ") +
                        tuiFit(person.name, nameWidth) + " " +
                        tuiFit(person.email, emailWidth) + " " +
                        tuiFit(person.updatedUtc, dateWidth) + " " +
                        tuiFit(person.id, idWidth);
                    lines.push_back(row);
                }
                lines.push_back("Showing " + std::to_string(first + 1) + "-" +
                    std::to_string(std::min(first + pageRows, visible.size())) +
                    " of " + std::to_string(visible.size()) + " filtered records.");
            }
            lines.push_back("ENTER inspect selected dossier  |  ESC clear filter");
            break;
        }
        case 2: {
            const auto visible = tuiVisibleInputs(state);
            const int innerWidth = std::max(12, centerWidth - 4);
            const int idWidth = std::max(8, std::min(20, innerWidth / 4));
            const int typeWidth = std::max(4, std::min(10, innerWidth / 10));
            const int stateWidth = std::max(6, std::min(14, innerWidth / 6));
            const int sizeWidth = std::max(5, std::min(9, innerWidth / 8));
            const int dateWidth = std::max(5, innerWidth - idWidth - typeWidth - stateWidth - sizeWidth - 4);
            lines = {
                "RAW INPUT EXPLORER  /  ADVANCED RECORD TABLE",
                "F2 filter across ID, type, source, status, date and file.",
                "FILTER: " + (state.explorerQuery.empty() ? std::string("ALL INPUTS") : state.explorerQuery),
                "SORT: " + std::string(tuiInputSortLabel(state.inputSort)) +
                    "    MATCHES: " + std::to_string(visible.size()) + " / " + std::to_string(state.inputs.size()),
                tuiFit("INPUT ID", idWidth) + " " + tuiFit("TYPE", typeWidth) + " " +
                    tuiFit("STATE", stateWidth) + " " + tuiFit("RECEIVED UTC", dateWidth) + " " +
                    tuiFit("BYTES", sizeWidth)
            };
            if (visible.empty()) {
                lines.push_back(state.inputs.empty() ? "No raw inputs stored." : "No raw inputs match this filter.");
            } else {
                const std::size_t pageRows = static_cast<std::size_t>(std::max(3, contentHeight - 10));
                const std::size_t first = state.selectedInput >= pageRows
                    ? state.selectedInput - pageRows + 1 : 0;
                for (std::size_t rowIndex = first;
                     rowIndex < visible.size() && rowIndex < first + pageRows; ++rowIndex) {
                    const auto& item = state.inputs[visible[rowIndex]];
                    const std::string row = (rowIndex == state.selectedInput ? "> " : "  ") +
                        tuiFit(item.id, idWidth) + " " +
                        tuiFit(item.kind, typeWidth) + " " +
                        tuiFit(item.processingState, stateWidth) + " " +
                        tuiFit(item.receivedUtc, dateWidth) + " " +
                        tuiFit(std::to_string(item.originalBytes), sizeWidth);
                    lines.push_back(row);
                }
                lines.push_back("Showing " + std::to_string(first + 1) + "-" +
                    std::to_string(std::min(first + pageRows, visible.size())) +
                    " of " + std::to_string(visible.size()) + " filtered records.");
            }
            lines.push_back("ENTER verify/open selected input  |  ESC clear filter");
            break;
        }
        case 3:
            lines = {"HUMAN REVIEW QUEUE", "Review items are read-only until explicitly handled.", "",
                "Press Enter to load the current queue (:review list)."};
            break;
        case 4:
            lines = {"RAW DATA INVENTORY", "Files: " + std::to_string(state.rawFiles), "",
                "Root: " + pathToUtf8(paths.storage.rawData), "",
                "Press Enter to scan the inventory. File contents are not opened."};
            break;
        case 5:
            lines = {"LOCAL AI CONFIGURATION", "Backend       : " + paths.aiBackend,
                "Extraction    : " + paths.aiModel,
                "Extractor     : " + std::string(state.aiReady ? "READY" : "NOT CONNECTED"),
                "Assistant     : " + paths.assistantModel,
                "Chat status   : " + std::string(state.assistantReady ? "READY" : "NOT CONNECTED"), "",
                "Extraction and conversation use independent prompts and model identities.",
                "Both requests stay on the local Ollama loopback endpoint.",
                "The assistant receives read-only, integrity-checked workspace context.",
                "Press Enter to inspect the full model configuration."};
            break;
        case 6:
            lines = {"FILESYSTEM STORAGE", "State : " + std::string(paths.storageState.ok ? "READY" : "UNAVAILABLE"),
                "Root  : " + pathToUtf8(paths.storage.root), "",
                "Personas       : " + pathToUtf8(paths.storage.persons),
                "Raw Data       : " + pathToUtf8(paths.storage.rawData),
                "Raw Inbox      : " + pathToUtf8(paths.storage.rawInbox),
                "Organizaciones : " + pathToUtf8(paths.storage.organizations),
                "Registro       : " + pathToUtf8(paths.storage.registry), "",
                "Press Enter to inspect storage status."};
            break;
        case 7:
            lines = {"KEYBOARD / WORKSPACE CONTROLS", "Up / Down  : move through navigation or the active record table",
                "Left/Right: switch between navigation and workspace",
                "Enter     : open the selected record or activate a section",
                "F1        : help",
                "F2        : filter Contacts or Raw Inputs; search contacts elsewhere",
                "F3        : multiline raw capture",
                "F4        : cycle sorting in the active explorer",
                "F5        : refresh records and local model status",
                "PgUp/PgDn : scroll long dashboards, results and chat history",
                "Type      : answer the question RDLIT asks in Interview",
                "Esc       : clear an explorer filter or the command line",
                "Settings  : 1-5 switch categories; P/C edit storage; E/X/A edit AI", "",
                "RDLIT INTERVIEW", "Open Interview. RDLIT asks who the dossier is about.",
                "Choose an existing contact by exact name/ID or write: nuevo: Full Name",
                "RDLIT asks one question at a time and adapts to each answer.",
                "Use :finish to save answers through the existing raw-input pipeline.",
                "Use :retry to repeat a failed question.",
                "Use :cancel to discard the temporary interview without saving."};
            break;
        case 8: {
            lines = {"RDLIT INTERVIEW  /  CONTACT DOSSIER",
                "MODEL: " + paths.assistantModel,
                "STATUS: " + std::string(state.assistantReady ? "READY" : "NOT CONNECTED"),
                "RDLIT asks one question at a time and adapts to your answers.",
                state.interviewPersonName.empty()
                    ? "SUBJECT: waiting for your selection"
                    : "SUBJECT: " + state.interviewPersonName,
                ""};
            if (state.chatHistory.empty()) {
                lines.push_back("Press Enter to start a new interview.");
            } else {
                for (const auto& turn : state.chatHistory) {
                    const std::string label = turn.role == "assistant" ? "RDLIT: " : "YOU: ";
                    lines.push_back(label + turn.content);
                    lines.emplace_back();
                }
            }
            if (state.interviewActive) {
                lines.push_back("ANSWER IN THE INPUT BAR BELOW.");
                lines.push_back(":finish  Save the interview and process its answers");
                lines.push_back(":cancel  Discard the interview without saving");
            } else {
                lines.push_back("Press Enter to start another interview.");
            }
            lines.push_back("Answers remain temporary until you choose :finish.");
            break;
        }
        case 9: {
            static const char* categories[] = {"GENERAL", "STORAGE", "AI", "PRIVACY", "OFFLINE"};
            lines = {"SETTINGS  /  " + std::string(categories[state.settingsCategory]),
                "[1] General   [2] Storage   [3] AI   [4] Privacy   [5] Offline", ""};
            if (state.settingsCategory == 0) {
                lines.push_back("APPLICATION");
                lines.push_back("Name              : RDLIT");
                lines.push_back("Version           : " + std::string(kVersion));
                lines.push_back("Configuration     : " + pathToUtf8(paths.configFile));
                lines.push_back("Interface language: English (the interface is currently English-only).");
                lines.push_back("");
                lines.push_back("No startup behavior or theme selector is implemented yet.");
            } else if (state.settingsCategory == 1) {
                lines.push_back("FILESYSTEM STORAGE");
                lines.push_back("Data directory    : " + pathToUtf8(paths.storage.root));
                lines.push_back("Storage status    : " + std::string(paths.storageState.ok ? "READY" : "UNAVAILABLE"));
                lines.push_back("Create if missing : " + std::string(paths.createStorageIfMissing ? "YES" : "NO"));
                lines.push_back("");
                lines.push_back("P  Change data directory");
                lines.push_back("C  Toggle automatic directory creation");
                lines.push_back("");
                lines.push_back("Changing the directory does not move or delete existing records.");
            } else if (state.settingsCategory == 2) {
                lines.push_back("LOCAL AI");
                lines.push_back("Processing        : " + std::string(paths.aiEnabled ? "ENABLED" : "DISABLED"));
                lines.push_back("Backend           : " + paths.aiBackend + " (local Ollama only)");
                lines.push_back("Extraction model  : " + paths.aiModel);
                lines.push_back("Interview model   : " + paths.assistantModel);
                lines.push_back("Extractor status  : " + std::string(state.aiReady ? "READY" : "NOT CONNECTED"));
                lines.push_back("Assistant status  : " + std::string(state.assistantReady ? "READY" : "NOT CONNECTED"));
                lines.push_back("");
                lines.push_back("E  Enable / disable local AI");
                lines.push_back("X  Change extraction model tag");
                lines.push_back("A  Change interview model tag");
                lines.push_back("");
                lines.push_back("Requests use the local Ollama loopback endpoint.");
            } else if (state.settingsCategory == 3) {
                lines.push_back("PRIVACY POLICY");
                lines.push_back("Biometric identity matching       : DISABLED");
                lines.push_back("Sensitive attribute inference     : DISABLED");
                lines.push_back("Confirm file attribution          : REQUIRED");
                lines.push_back("Preserve original files           : ENABLED");
                lines.push_back("");
                lines.push_back("These are enforced application policies, not user-editable switches.");
                lines.push_back("Sensitive input redaction runs before Raw Data is written.");
            } else {
                lines.push_back("OFFLINE POLICY");
                lines.push_back("Network access                    : DISABLED");
                lines.push_back("Remote model API                  : DISABLED");
                lines.push_back("Automatic model downloads         : DISABLED");
                lines.push_back("");
                lines.push_back("RDLIT is local-first. Ollama must be installed and managed separately.");
                lines.push_back("These restrictions are enforced by the current application build.");
            }
            lines.push_back("");
            lines.push_back("Changes are saved to config/rdlit.toml where the setting is editable.");
            break;
        }
        case 10:
            lines = {"EXIT RDLIT", "Press Enter to close the terminal session.", "", "No data is deleted when the application exits."};
            break;
        default: break;
        }
    }
    if (!state.metricsError.empty()) {
        lines.emplace_back();
        lines.push_back("DATA WARNING: " + state.metricsError);
    }

    const int textWidth = std::max(10, centerWidth - 4);
    std::vector<std::string> displayLines;
    for (const auto& sourceLine : lines) {
        const auto wrapped = tuiLines(sourceLine, textWidth);
        if (wrapped.empty()) displayLines.emplace_back();
        else displayLines.insert(displayLines.end(), wrapped.begin(), wrapped.end());
    }
    int row = contentY + 2;
    const int lastRow = contentY + contentHeight - 2;
    const std::size_t availableRows = static_cast<std::size_t>(std::max(0, lastRow - row));
    const bool scrollableView = !state.result.empty() || state.section == 0 || state.section == 8 || state.section == 9;
    if (scrollableView) {
        const std::size_t viewportRows = displayLines.size() > availableRows && availableRows > 1
            ? availableRows - 1 : availableRows;
        const std::size_t maxScroll = displayLines.size() > viewportRows
            ? displayLines.size() - viewportRows : 0;
        state.resultScroll = std::min(state.resultScroll, maxScroll);
        const std::size_t end = std::min(displayLines.size(), state.resultScroll + viewportRows);
        for (std::size_t i = state.resultScroll; i < end; ++i) {
            const auto& line = displayLines[i];
            Tone tone = Tone::primary;
            if (line.find("READY") != std::string::npos) tone = Tone::success;
            else if (line.find("NOT CONNECTED") != std::string::npos || line.find("UNAVAILABLE") != std::string::npos) tone = Tone::warning;
            else if (line.rfind("> ", 0) == 0) tone = Tone::accent;
            tuiPut(row++, centerX + 2, line, textWidth, tone);
        }
        if (displayLines.size() > availableRows && availableRows > 0) {
            const std::string hint = state.section == 0 ? "Dashboard lines " :
                (state.section == 8 ? "Interview lines " : "Lines ");
            const std::string scrollHint = hint + std::to_string(state.resultScroll + 1) + "-" +
                std::to_string(end) + " of " + std::to_string(displayLines.size()) +
                "  |  PgUp/PgDn scroll";
            tuiPut(lastRow - 1, centerX + 2, scrollHint, textWidth, Tone::muted);
        }
    } else {
        for (const auto& line : displayLines) {
            if (row >= lastRow) break;
            Tone tone = Tone::primary;
            if (line.find("READY") != std::string::npos) tone = Tone::success;
            else if (line.find("NOT CONNECTED") != std::string::npos || line.find("UNAVAILABLE") != std::string::npos) tone = Tone::warning;
            else if (line.rfind("> ", 0) == 0) tone = Tone::accent;
            tuiPut(row++, centerX + 2, line, textWidth, tone);
        }
    }

    if (showRightPanel) {
        const int sx = rightX + 2;
        const int sw = rightWidth - 4;
        int sy = contentY + 2;
        const std::vector<std::pair<std::string, std::string>> metrics = {
            {"Storage", paths.storageState.ok ? "READY" : "ERROR"},
            {"Contacts", std::to_string(state.people.size())},
            {"Raw inputs", std::to_string(state.inputs.size())},
            {"Extractor", state.aiReady ? "READY" : "OFFLINE"},
            {"Assistant", state.assistantReady ? "READY" : "OFFLINE"}
        };
        for (const auto& metric : metrics) {
            if (sy >= contentY + statusHeight - 1) break;
            const Tone tone = metric.second == "READY" ? Tone::success :
                (metric.second == "ERROR" || metric.second == "OFFLINE" ? Tone::warning : Tone::primary);
            tuiPut(sy++, sx, metric.first + ": " + metric.second, sw, tone);
        }
        const int qy = contentY + statusHeight + 1;
        const std::vector<std::string> actions = {"F1  Help", "F2  Filter", "F3  Capture",
            "F4  Sort", "F5  Refresh", "TAB Focus", "ENTER Open/Ask"};
        int ay = qy;
        for (const auto& action : actions) {
            if (ay >= contentY + contentHeight - 1) break;
            tuiPut(ay++, sx, action, sw, Tone::accent);
        }
    }

    if (state.modalOpen) {
        const int modalWidth = std::min(centerWidth - 4, std::max(42, width / 2));
        const int modalHeight = std::min(static_cast<int>(state.modalLines.size()) + 4, contentHeight - 2);
        const int modalX = centerX + std::max(1, (centerWidth - modalWidth) / 2);
        const int modalY = contentY + std::max(1, (contentHeight - modalHeight) / 2);
        tuiBox(modalX, modalY, modalWidth, modalHeight, state.modalTitle);
        int modalRow = modalY + 2;
        for (const auto& modalLine : state.modalLines) {
            if (modalRow >= modalY + modalHeight - 1) break;
            tuiPut(modalRow++, modalX + 2, modalLine, modalWidth - 4,
                modalLine.find("Confirm") != std::string::npos ? Tone::warning : Tone::primary);
        }
    }

    tuiPut(footerY, 1, "+" + std::string(static_cast<std::size_t>(width - 2), '-') + "+", width, Tone::muted);
    const std::string commandLine = state.command.empty() && !state.editingCommand
        ? (state.section == 8
            ? (state.interviewActive ? "RDLIT> Type your answer..." : "RDLIT> Press Enter to start interview...")
            : "RDLIT> Enter command or raw text...")
        : "RDLIT> " + state.command;
    tuiPut(footerY + 1, 3, commandLine, width - 5,
        state.editingCommand ? Tone::primary : Tone::muted);
    tuiPut(footerY + 2, 3, "F1 Help  F2 Filter  F3 Capture  F4 Sort  F5 Refresh  TAB Focus  ENTER Open/Answer  PGUP/PGDN Scroll  ESC Clear", width - 6, Tone::muted);
    if (state.editingCommand) {
        const std::string beforeCursor = state.command.substr(0, state.commandCursor);
        std::cout << "\x1b[?25h\x1b[" << footerY + 1 << ';'
                  << std::min(width - 2, 10 + tuiColumns(beforeCursor)) << 'H';
    } else {
        std::cout << "\x1b[?25l";
    }
    std::cout.flush();
#endif
}

std::string tuiPrompt(const std::string& label) {
#ifdef _WIN32
    std::string value;
    wchar_t pendingHighSurrogate = 0;
    std::cout << "\x1b[?25h\x1b[2K\r" << label << std::flush;
    while (true) {
        const int key = _getwch();
        if (key == 13) break;
        if (key == 27) return {};
        if (key == 0 || key == 0xE0) { _getwch(); continue; }
        if (key == 8) {
            if (!value.empty()) {
                tuiEraseLastUtf8(value);
                pendingHighSurrogate = 0;
                std::cout << "\b \b" << std::flush;
            }
        } else if (key >= 32 && key <= 0xFFFF) {
            const std::size_t before = value.size();
            tuiAppendWide(value, static_cast<wchar_t>(key), pendingHighSurrogate);
            if (value.size() > before)
                std::cout.write(value.data() + before, static_cast<std::streamsize>(value.size() - before)) << std::flush;
        }
    }
    return value;
#else
    (void)label;
    return {};
#endif
}

bool tuiSaveAiSettings(const RuntimePaths& paths, bool enabled,
    const std::string& extractionModel, const std::string& assistantModel) {
    std::vector<std::string> lines;
    {
        std::ifstream input(paths.configFile, std::ios::binary);
        if (!input) return false;
        std::string line;
        while (std::getline(input, line)) lines.push_back(line);
        if (input.bad()) return false;
    }
    bool inAi = false;
    bool aiFound = false, backendFound = false, modelFound = false;
    bool assistantFound = false, enabledFound = false;
    for (auto& line : lines) {
        const std::string clean = trim(line);
        if (clean.size() >= 2 && clean.front() == '[' && clean.back() == ']') {
            if (inAi) break;
            inAi = trim(clean.substr(1, clean.size() - 2)) == "ai";
            aiFound = aiFound || inAi;
            continue;
        }
        if (!inAi) continue;
        const auto equals = clean.find('=');
        if (equals == std::string::npos) continue;
        const std::string key = trim(clean.substr(0, equals));
        if (key == "backend") { line = "backend = \"ollama\""; backendFound = true; }
        else if (key == "model") { line = "model = \"" + extractionModel + "\""; modelFound = true; }
        else if (key == "assistant_model") { line = "assistant_model = \"" + assistantModel + "\""; assistantFound = true; }
        else if (key == "enabled") { line = std::string("enabled = ") + (enabled ? "true" : "false"); enabledFound = true; }
    }
    if (!aiFound) {
        lines.emplace_back();
        lines.emplace_back("[ai]");
    }
    if (!backendFound) lines.emplace_back("backend = \"ollama\"");
    if (!modelFound) lines.emplace_back("model = \"" + extractionModel + "\"");
    if (!assistantFound) lines.emplace_back("assistant_model = \"" + assistantModel + "\"");
    if (!enabledFound) lines.emplace_back(std::string("enabled = ") + (enabled ? "true" : "false"));
    const fs::path temporary = paths.configFile.parent_path() / "rdlit.toml.settings.tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) return false;
        for (const auto& line : lines) output << line << "\n";
        output.flush();
        if (!output) { output.close(); std::error_code ignored; fs::remove(temporary, ignored); return false; }
    }
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), paths.configFile.c_str(),
        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::error_code ignored; fs::remove(temporary, ignored); return false;
    }
#else
    std::error_code ec;
    fs::rename(temporary, paths.configFile, ec);
    if (ec) { fs::remove(temporary, ec); return false; }
#endif
    return true;
}

bool tuiSaveStoragePolicy(const RuntimePaths& paths, bool createIfMissing) {
    std::vector<std::string> lines;
    {
        std::ifstream input(paths.configFile, std::ios::binary);
        if (!input) return false;
        std::string line;
        while (std::getline(input, line)) lines.push_back(line);
        if (input.bad()) return false;
    }
    bool inStorage = false, sectionFound = false, settingFound = false;
    std::size_t sectionEnd = lines.size();
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::string clean = trim(lines[i]);
        if (clean.size() >= 2 && clean.front() == '[' && clean.back() == ']') {
            if (inStorage) { sectionEnd = i; break; }
            inStorage = trim(clean.substr(1, clean.size() - 2)) == "storage";
            sectionFound = sectionFound || inStorage;
            continue;
        }
        if (!inStorage) continue;
        const auto equals = clean.find('=');
        if (equals != std::string::npos && trim(clean.substr(0, equals)) == "create_if_missing") {
            lines[i] = std::string("create_if_missing = ") + (createIfMissing ? "true" : "false");
            settingFound = true;
            break;
        }
    }
    if (!settingFound) {
        if (!sectionFound) {
            lines.emplace_back();
            lines.emplace_back("[storage]");
            lines.emplace_back(std::string("create_if_missing = ") + (createIfMissing ? "true" : "false"));
        } else {
            lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(sectionEnd),
                std::string("create_if_missing = ") + (createIfMissing ? "true" : "false"));
        }
    }
    const fs::path temporary = paths.configFile.parent_path() / "rdlit.toml.storage.tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) return false;
        for (const auto& line : lines) output << line << "\n";
        output.flush();
        if (!output) { output.close(); std::error_code ignored; fs::remove(temporary, ignored); return false; }
    }
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), paths.configFile.c_str(),
        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::error_code ignored; fs::remove(temporary, ignored); return false;
    }
#else
    std::error_code ec;
    fs::rename(temporary, paths.configFile, ec);
    if (ec) { fs::remove(temporary, ec); return false; }
#endif
    return true;
}

void tuiActivateSection(TuiState& state, RuntimePaths& paths) {
    state.result.clear();
    state.resultTitle.clear();
    switch (state.section) {
    case 0: break;
    case 1:
    case 2: state.workspaceFocus = true; break;
    case 3: tuiRunCommand(state, paths, ":review list"); break;
    case 4: tuiRunCommand(state, paths, ":scan"); break;
    case 5: tuiRunCommand(state, paths, ":model"); break;
    case 6: tuiRunCommand(state, paths, ":storage"); break;
    case 7: tuiRunCommand(state, paths, ":help"); break;
    case 8:
        if (!state.interviewActive) tuiStartInterview(state);
        state.workspaceFocus = false;
        state.resultScroll = std::numeric_limits<std::size_t>::max();
        break;
    case 9:
        state.workspaceFocus = false;
        state.resultScroll = 0;
        break;
    case 10:
        state.modalOpen = true;
        state.modalTitle = "CLOSE RDLIT";
        state.modalLines = {"Close the current terminal session?", "", "No records or files will be deleted.", "", "Y / ENTER  Confirm exit", "N / ESC     Return to workspace"};
        break;
    default: break;
    }
}

struct TuiInputMode {
#ifdef _WIN32
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD previousMode = 0;
    bool configured = false;

    TuiInputMode() {
        if (input == INVALID_HANDLE_VALUE || input == nullptr) return;
        if (!GetConsoleMode(input, &previousMode)) return;
        DWORD mode = previousMode;
        mode &= ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_QUICK_EDIT_MODE |
                  ENABLE_PROCESSED_INPUT);
        mode |= ENABLE_EXTENDED_FLAGS | ENABLE_WINDOW_INPUT;
        configured = SetConsoleMode(input, mode) != 0;
    }

    ~TuiInputMode() {
        if (configured) SetConsoleMode(input, previousMode);
    }
#endif
};

int tuiReadKey() {
#ifdef _WIN32
    static int pendingExtended = -1;
    if (pendingExtended >= 0) {
        const int key = pendingExtended;
        pendingExtended = -1;
        return key;
    }

    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    if (input == INVALID_HANDLE_VALUE || input == nullptr) return 27;

    INPUT_RECORD event{};
    DWORD eventsRead = 0;
    for (;;) {
        if (!ReadConsoleInputW(input, &event, 1, &eventsRead) || eventsRead == 0)
            return 27;
        if (event.EventType != KEY_EVENT || !event.Event.KeyEvent.bKeyDown)
            continue;

        const KEY_EVENT_RECORD& key = event.Event.KeyEvent;
        const WORD vk = key.wVirtualKeyCode;
        const wchar_t ch = key.uChar.UnicodeChar;
        int scan = 0;
        switch (vk) {
        case VK_UP: scan = 72; break;
        case VK_DOWN: scan = 80; break;
        case VK_LEFT: scan = 75; break;
        case VK_RIGHT: scan = 77; break;
        case VK_HOME: scan = 71; break;
        case VK_END: scan = 79; break;
        case VK_PRIOR: scan = 73; break;
        case VK_NEXT: scan = 81; break;
        case VK_DELETE: scan = 83; break;
        case VK_F1: scan = 59; break;
        case VK_F2: scan = 60; break;
        case VK_F3: scan = 61; break;
        case VK_F4: scan = 62; break;
        case VK_F5: scan = 63; break;
        default: break;
        }
        if (scan != 0) {
            pendingExtended = scan;
            return 0;
        }
        if (vk == VK_RETURN) return 13;
        if (vk == VK_BACK) return 8;
        if (vk == VK_TAB) return 9;
        if (vk == VK_ESCAPE) return 27;
        if (vk == 'C' && (key.dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)))
            return 3;
        if (ch != 0) return static_cast<int>(ch);
    }
#else
    return -1;
#endif
}

void runTerminalUi(RuntimePaths& paths) {
#ifdef _WIN32
    SetConsoleTitleW(L"RDLIT");
    TuiInputMode inputMode;
    TuiState state;
    wchar_t pendingHighSurrogate = 0;
    tuiRefresh(state, paths);
    std::cout << "\x1b[?1049h\x1b[?25l";
    while (state.running) {
        tuiDraw(state, paths);
        int key = tuiReadKey();

        if (state.modalOpen) {
            if (key == 27 || key == 'n' || key == 'N') {
                state.modalOpen = false;
                state.modalTitle.clear();
                state.modalLines.clear();
                state.section = 0;
                state.workspaceFocus = false;
            } else if (key == 13 || key == 'y' || key == 'Y') {
                state.modalOpen = false;
                state.running = false;
            }
            continue;
        }

        // Command editing owns the keyboard while active. Navigation shortcuts
        // must not steal focus or execute actions in the middle of a command.
        if (state.editingCommand) {
            if (key == 0 || key == 0xE0) {
                if (pendingHighSurrogate != 0) pendingHighSurrogate = 0;
                const int ext = tuiReadKey();
                switch (ext) {
                case 75:
                    state.commandCursor = tuiPreviousUtf8(state.command, state.commandCursor);
                    break;
                case 77:
                    state.commandCursor = tuiNextUtf8(state.command, state.commandCursor);
                    break;
                case 71:
                    state.commandCursor = 0;
                    break;
                case 79:
                    state.commandCursor = state.command.size();
                    break;
                case 83:
                    if (state.commandCursor < state.command.size()) {
                        const std::size_t next = tuiNextUtf8(state.command, state.commandCursor);
                        state.command.erase(state.commandCursor, next - state.commandCursor);
                    }
                    break;
                default:
                    break; // Navigation and function keys do not hijack command editing.
                }
                continue;
            }

            if (key == 13) {
                const std::string command = state.command;
                if (state.section == 8) {
                    if (!state.interviewActive) tuiStartInterview(state);
                    tuiInterviewReply(state, paths, command);
                } else {
                    tuiRunCommand(state, paths, command);
                }
                pendingHighSurrogate = 0;
                continue;
            }
            if (key == 27 || key == 3) {
                state.command.clear();
                state.commandCursor = 0;
                state.editingCommand = false;
                pendingHighSurrogate = 0;
                continue;
            }
            if (key == 8) {
                if (state.commandCursor > 0) {
                    const std::size_t previous = tuiPreviousUtf8(state.command, state.commandCursor);
                    state.command.erase(previous, state.commandCursor - previous);
                    state.commandCursor = previous;
                }
                pendingHighSurrogate = 0;
                continue;
            }
            if (key == 9) {
                pendingHighSurrogate = 0;
                continue; // TAB is reserved for focus navigation outside the editor.
            }
            if (key >= 32 && key <= 0xFFFF && state.command.size() < 2048) {
                std::string encoded;
                tuiAppendWide(encoded, static_cast<wchar_t>(key), pendingHighSurrogate);
                if (!encoded.empty()) {
                    state.command.insert(state.commandCursor, encoded);
                    state.commandCursor += encoded.size();
                }
                continue;
            }

            // Do not carry an unmatched UTF-16 high surrogate across unrelated keys.
            if (pendingHighSurrogate != 0) pendingHighSurrogate = 0;
            continue;
        }

        if (key == 0 || key == 0xE0) {
            if (pendingHighSurrogate != 0) pendingHighSurrogate = 0;
            const int ext = tuiReadKey();
            switch (ext) {
            case 72:
                if (state.editingCommand) break;
                if (!state.result.empty()) { state.resultScroll = state.resultScroll > 0 ? state.resultScroll - 1 : 0; break; }
                if (state.workspaceFocus && state.section == 1) {
                    const auto visible = tuiVisiblePeople(state);
                    if (!visible.empty()) state.selectedPerson = state.selectedPerson == 0 ? 0 : state.selectedPerson - 1;
                } else if (state.workspaceFocus && state.section == 2) {
                    const auto visible = tuiVisibleInputs(state);
                    if (!visible.empty()) state.selectedInput = state.selectedInput == 0 ? 0 : state.selectedInput - 1;
                }
                else if (!state.workspaceFocus) {
                    state.section = (state.section + kTuiSectionCount - 1) % kTuiSectionCount;
                    state.result.clear(); state.resultTitle.clear();
                }
                break;
            case 80:
                if (state.editingCommand) break;
                if (!state.result.empty()) { ++state.resultScroll; break; }
                if (state.workspaceFocus && state.section == 1) {
                    const auto visible = tuiVisiblePeople(state);
                    if (!visible.empty()) state.selectedPerson = std::min(state.selectedPerson + 1, visible.size() - 1);
                } else if (state.workspaceFocus && state.section == 2) {
                    const auto visible = tuiVisibleInputs(state);
                    if (!visible.empty()) state.selectedInput = std::min(state.selectedInput + 1, visible.size() - 1);
                }
                else if (!state.workspaceFocus) {
                    state.section = (state.section + 1) % kTuiSectionCount;
                    state.result.clear(); state.resultTitle.clear();
                }
                break;
            case 75:
                if (state.editingCommand) state.commandCursor = tuiPreviousUtf8(state.command, state.commandCursor);
                else state.workspaceFocus = false;
                break;
            case 77:
                if (state.editingCommand) state.commandCursor = tuiNextUtf8(state.command, state.commandCursor);
                else state.workspaceFocus = true;
                break;
            case 73:
                if (!state.editingCommand) state.resultScroll = state.resultScroll > 5 ? state.resultScroll - 5 : 0;
                break; // Page Up
            case 81:
                if (!state.editingCommand) state.resultScroll += 5;
                break; // Page Down
            case 71:
                if (state.editingCommand) state.commandCursor = 0;
                else state.resultScroll = 0;
                break; // Home
            case 79:
                if (state.editingCommand) state.commandCursor = state.command.size();
                else state.resultScroll = std::numeric_limits<std::size_t>::max();
                break; // End
            case 83: // Delete
                if (state.editingCommand && state.commandCursor < state.command.size()) {
                    const std::size_t next = tuiNextUtf8(state.command, state.commandCursor);
                    state.command.erase(state.commandCursor, next - state.commandCursor);
                }
                break;
            case 59: tuiRunCommand(state, paths, ":help"); break; // F1
            case 60: {
                if (state.section == 1 || state.section == 2) {
                    const std::string label = state.section == 1 ? "Filter contacts: " : "Filter raw inputs: ";
                    state.explorerQuery = tuiPrompt(label);
                    state.selectedPerson = 0;
                    state.selectedInput = 0;
                    state.result.clear();
                    state.resultTitle.clear();
                    state.resultScroll = 0;
                    state.notification = state.explorerQuery.empty() ? "Explorer filter cleared" : "Explorer filter applied";
                    tuiRefresh(state, paths);
                } else {
                    const std::string query = tuiPrompt("Search contacts: ");
                    if (!query.empty()) {
                        std::string escaped;
                        for (char c : query) {
                            if (c == '\\' || c == '"') escaped.push_back('\\');
                            escaped.push_back(c);
                        }
                        tuiRunCommand(state, paths, ":person search \"" + escaped + "\"");
                    }
                }
                break;
            }
            case 61: tuiRunCommand(state, paths, ":capture"); break; // F3
            case 62:
                if (state.section == 1) {
                    state.peopleSort = (state.peopleSort + 1) % 4;
                    state.selectedPerson = 0;
                    state.notification = std::string("Contacts sorted: ") + tuiPeopleSortLabel(state.peopleSort);
                } else if (state.section == 2) {
                    state.inputSort = (state.inputSort + 1) % 4;
                    state.selectedInput = 0;
                    state.notification = std::string("Raw inputs sorted: ") + tuiInputSortLabel(state.inputSort);
                }
                break; // F4
            case 63: state.result.clear(); state.resultTitle.clear(); tuiRefresh(state, paths); break; // F5
            default: break;
            }
            continue;
        }
        if (key == 9) { state.workspaceFocus = !state.workspaceFocus; continue; } // Tab
        if (key == 27) {
            if (state.editingCommand) {
                state.command.clear();
                state.commandCursor = 0;
                state.editingCommand = false;
            } else if ((state.section == 1 || state.section == 2) && !state.explorerQuery.empty()) {
                state.explorerQuery.clear();
                state.selectedPerson = 0;
                state.selectedInput = 0;
                state.notification = "Explorer filter cleared";
                tuiRefresh(state, paths);
            } else {
                state.workspaceFocus = false;
            }
            continue;
        }
        if (key == 13) {
            if (state.editingCommand) {
                const std::string command = state.command;
                if (state.section == 8) {
                    if (!state.interviewActive) tuiStartInterview(state);
                    tuiInterviewReply(state, paths, command);
                } else {
                    tuiRunCommand(state, paths, command);
                }
            } else if (state.workspaceFocus && state.section == 1) {
                const auto visible = tuiVisiblePeople(state);
                if (!visible.empty() && state.selectedPerson < visible.size())
                    tuiRunCommand(state, paths, ":person show " + state.people[visible[state.selectedPerson]].id);
            } else if (state.workspaceFocus && state.section == 2) {
                const auto visible = tuiVisibleInputs(state);
                if (!visible.empty() && state.selectedInput < visible.size())
                    tuiRunCommand(state, paths, ":input show " + state.inputs[visible[state.selectedInput]].id);
            } else {
                tuiActivateSection(state, paths);
            }
            continue;
        }
        if (key == 8) {
            if (state.editingCommand && state.commandCursor > 0) {
                const std::size_t previous = tuiPreviousUtf8(state.command, state.commandCursor);
                state.command.erase(previous, state.commandCursor - previous);
                state.commandCursor = previous;
            }
            pendingHighSurrogate = 0;
            continue;
        }
        if (key == 3) { state.running = false; continue; } // Ctrl+C
        if (state.section == 9 && !state.editingCommand) {
            if (key >= '1' && key <= '5') {
                state.settingsCategory = static_cast<int>(key - '1');
                state.resultScroll = 0;
                continue;
            }
            if (state.settingsCategory == 1 && (key == 'p' || key == 'P')) {
                const std::string value = trim(tuiPrompt("New data directory: "));
                if (value.empty()) continue;
                if (value.find('"') != std::string::npos ||
                    value.find_first_of("\\r\\n") != std::string::npos) {
                    state.notification = "Invalid directory path";
                    continue;
                }
                tuiRunCommand(state, paths, ":storage set \"" + value + "\"");
                continue;
            }
            if (state.settingsCategory == 1 && (key == 'c' || key == 'C')) {
                const bool next = !paths.createStorageIfMissing;
                rdlit::StorageResult prepared = paths.storageState;
                if (next && !paths.storageState.ok) prepared = rdlit::prepareStorage(paths.storage);
                if (next && !prepared.ok) {
                    state.notification = "Storage directory could not be prepared";
                } else if (tuiSaveStoragePolicy(paths, next)) {
                    paths.createStorageIfMissing = next;
                    if (next) paths.storageState = prepared;
                    state.notification = "Storage settings saved";
                    tuiRefresh(state, paths);
                } else {
                    state.notification = "Could not save storage settings";
                }
                continue;
            }
            if (state.settingsCategory == 2 &&
                (key == 'e' || key == 'E' || key == 'x' || key == 'X' ||
                 key == 'a' || key == 'A')) {
                bool enabled = paths.aiEnabled;
                std::string extractionModel = paths.aiModel;
                std::string assistantModel = paths.assistantModel;
                if (key == 'e' || key == 'E') {
                    enabled = !enabled;
                } else {
                    const bool editingExtractor = key == 'x' || key == 'X';
                    const std::string value = trim(tuiPrompt(
                        editingExtractor ? "Extraction model name: " : "Interview model name: "));
                    if (value.empty()) continue;
                    const bool validModelTag = value.size() <= 160 &&
                        std::all_of(value.begin(), value.end(), [](unsigned char ch) {

                            return std::isalnum(ch) != 0 || ch == '_' || ch == '-' ||
                                ch == '.' || ch == ':' || ch == '/';
                        });
                    if (!validModelTag) {
                        state.notification = "Invalid model tag; use letters, numbers, . _ - : /";
                        continue;
                    }
                    if (editingExtractor) extractionModel = value;
                    else assistantModel = value;
                }
                if (tuiSaveAiSettings(paths, enabled, extractionModel, assistantModel)) {
                    paths.aiEnabled = enabled;
                    paths.aiBackend = "ollama";
                    paths.aiModel = extractionModel;
                    paths.assistantModel = assistantModel;
                    state.notification = "AI settings saved";
                    tuiRefresh(state, paths);
                } else {
                    state.notification = "Could not save AI settings";
                }
                continue;
            }
        }
        if (key >= 32 && key <= 0xFFFF) {
            if (!state.editingCommand) {
                state.editingCommand = true;
                state.command.clear();
                state.commandCursor = 0;
            }
            if (state.command.size() < 2048) {
                std::string encoded;
                tuiAppendWide(encoded, static_cast<wchar_t>(key), pendingHighSurrogate);
                if (!encoded.empty()) {
                    state.command.insert(state.commandCursor, encoded);
                    state.commandCursor += encoded.size();
                }
            }
            continue;
        }
        if ((key == 'r' || key == 'R') && !state.editingCommand) {
            state.result.clear();
            state.resultTitle.clear();
            tuiRefresh(state, paths);
        }
    }
    std::cout << "\x1b[?25h\x1b[?1049l" << std::flush;
#endif
}
