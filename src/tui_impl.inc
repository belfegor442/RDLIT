// RDLIT interactive console UI. Included inside the main translation unit's
// anonymous namespace; the command handlers and storage APIs remain unchanged.
struct TuiState {
    int section = 0;
    bool workspaceFocus = false;
    bool editingCommand = false;
    bool running = true;
    std::size_t selectedPerson = 0;
    std::size_t selectedInput = 0;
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
    "Raw Data", "Local Model", "Storage", "Help", "Exit"
};
constexpr int kTuiSectionCount = 9;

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

struct TuiRgb {
    int r;
    int g;
    int b;
};

constexpr TuiRgb kTuiBackground{12, 17, 29};
constexpr TuiRgb kTuiSurface{29, 36, 51};
constexpr TuiRgb kTuiRaised{39, 48, 65};
constexpr TuiRgb kTuiBorder{91, 108, 128};
constexpr TuiRgb kTuiGreen{137, 215, 226};
constexpr TuiRgb kTuiIvory{225, 232, 241};
constexpr TuiRgb kTuiMuted{145, 159, 178};
constexpr TuiRgb kTuiSuccess{112, 190, 169};
constexpr TuiRgb kTuiAmber{226, 183, 116};
constexpr TuiRgb kTuiRed{218, 126, 137};
constexpr TuiRgb kTuiBlue{119, 177, 220};

TuiRgb tuiToneColor(Tone tone) {
    switch (tone) {
    case Tone::primary: return kTuiGreen;
    case Tone::accent: return kTuiIvory;
    case Tone::success: return kTuiSuccess;
    case Tone::warning: return kTuiAmber;
    case Tone::error: return kTuiRed;
    case Tone::muted: return kTuiMuted;
    case Tone::info: return kTuiBlue;
    }
    return kTuiGreen;
}

void tuiColorPut(int row, int column, std::string_view value, int width,
    TuiRgb foreground, TuiRgb background, bool bold = false) {
    if (width <= 0) return;
    std::cout << "\x1b[" << row << ';' << column << 'H'
        << (bold ? "\x1b[1m" : "")
        << "\x1b[38;2;" << foreground.r << ';' << foreground.g << ';' << foreground.b
        << ";48;2;" << background.r << ';' << background.g << ';' << background.b << 'm'
        << tuiFit(value, width) << "\x1b[0m";
}

void tuiSurfaceFill(int x, int y, int width, int height, TuiRgb background) {
    if (width <= 0 || height <= 0) return;
    for (int row = 0; row < height; ++row)
        tuiColorPut(y + row, x, {}, width, kTuiMuted, background);
}

void tuiPut(int row, int column, std::string_view value, int width, Tone tone = Tone::primary, bool selected = false) {
    if (selected) {
        tuiColorPut(row, column, value, width, kTuiBackground, kTuiGreen, true);
        return;
    }
    tuiColorPut(row, column, value, width, tuiToneColor(tone), kTuiSurface);
}

void tuiBox(int x, int y, int width, int height, std::string_view title = {}) {
    if (width < 3 || height < 2) return;
    std::string horizontal;
    horizontal.reserve(static_cast<std::size_t>(width - 2) * 3);
    for (int i = 0; i < width - 2; ++i) horizontal += "─";
    tuiColorPut(y, x, "┌" + horizontal + "┐", width, kTuiBorder, kTuiBackground);
    for (int row = 1; row < height - 1; ++row) {
        tuiColorPut(y + row, x, "│", 1, kTuiBorder, kTuiBackground);
        tuiColorPut(y + row, x + width - 1, "│", 1, kTuiBorder, kTuiBackground);
    }
    tuiColorPut(y + height - 1, x, "└" + horizontal + "┘", width, kTuiBorder, kTuiBackground);
    if (!title.empty() && width > 8) {
        const std::string caption = "  " + std::string(title) + "  ";
        tuiPut(y, x + 2, caption, std::min(tuiColumns(caption), width - 4), Tone::primary);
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
    if (state.selectedPerson >= state.people.size()) state.selectedPerson = state.people.empty() ? 0 : state.people.size() - 1;
    if (state.selectedInput >= state.inputs.size()) state.selectedInput = state.inputs.empty() ? 0 : state.inputs.size() - 1;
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

void tuiDrawMetricCard(int x, int y, int width, int height,
    std::string_view title, const std::string& value, std::string_view detail) {
    if (width < 12 || height < 5) return;
    tuiSurfaceFill(x + 1, y + 1, width - 2, height - 2, kTuiRaised);
    tuiBox(x, y, width, height, title);
    tuiColorPut(y + 2, x + 2, value, width - 4, kTuiGreen, kTuiRaised, true);
    tuiColorPut(y + height - 2, x + 2, detail, width - 4, kTuiMuted, kTuiRaised);
}

void tuiDrawOverview(const TuiState& state, const RuntimePaths& paths,
    int x, int y, int width, int height) {
    if (width < 30 || height < 7) {
        tuiPut(y, x, "WORKSPACE OVERVIEW", width, Tone::accent);
        tuiPut(y + 1, x, "Contacts: " + std::to_string(state.people.size()), width, Tone::primary);
        tuiPut(y + 2, x, "Raw inputs: " + std::to_string(state.inputs.size()), width, Tone::primary);
        tuiPut(y + 3, x, "Raw data files: " + std::to_string(state.rawFiles), width, Tone::primary);
        return;
    }

    tuiPut(y, x, "WORKSPACE  /  OPERATIONS", width, Tone::muted);
    tuiPut(y + 1, x, "A clear view of records and source material", width, Tone::accent);
    tuiPut(y + 2, x, "LOCAL-FIRST  /  PRIVATE STORAGE  /  CONTROLLED REVIEW", width, Tone::muted);

    const int cardY = y + 4;
    const int cardHeight = 5;
    const int gap = 1;
    const int cardWidth = (width - gap * 2) / 3;
    if (cardWidth >= 12 && cardY + cardHeight <= y + height) {
        const int thirdWidth = width - (cardWidth * 2) - gap * 2;
        tuiDrawMetricCard(x, cardY, cardWidth, cardHeight,
            "CONTACTS", std::to_string(state.people.size()), "PROFILE RECORDS");
        tuiDrawMetricCard(x + cardWidth + gap, cardY, cardWidth, cardHeight,
            "RAW INPUTS", std::to_string(state.inputs.size()), "CAPTURED SOURCES");
        tuiDrawMetricCard(x + (cardWidth + gap) * 2, cardY, thirdWidth, cardHeight,
            "RAW DATA", std::to_string(state.rawFiles), "RAW DATA FILES");
    } else {
        tuiPut(cardY, x, "CONTACTS  " + std::to_string(state.people.size()), width, Tone::primary);
        tuiPut(cardY + 1, x, "RAW INPUTS  " + std::to_string(state.inputs.size()), width, Tone::primary);
        tuiPut(cardY + 2, x, "RAW DATA FILES  " + std::to_string(state.rawFiles), width, Tone::primary);
    }

    const int lowerY = cardY + cardHeight + 1;
    const int lowerHeight = y + height - lowerY - 1;
    if (lowerHeight >= 5 && width >= 46) {
        const int leftWidth = (width - 1) / 2;
        const int rightWidth = width - leftWidth - 1;
        const int rightX = x + leftWidth + 1;
        tuiSurfaceFill(x + 1, lowerY + 1, leftWidth - 2, lowerHeight - 2, kTuiRaised);
        tuiSurfaceFill(rightX + 1, lowerY + 1, rightWidth - 2, lowerHeight - 2, kTuiRaised);
        tuiBox(x, lowerY, leftWidth, lowerHeight, "RECORD VOLUME");
        tuiBox(rightX, lowerY, rightWidth, lowerHeight, "SESSION ACTIVITY");

        const std::size_t maxRecords = std::max({
            state.people.size(), state.inputs.size(), state.rawFiles, std::size_t{1}});
        const int labelWidth = std::min(12, std::max(8, leftWidth / 3));
        const int barWidth = std::max(2, leftWidth - labelWidth - 10);
        const std::vector<std::pair<std::string, std::size_t>> metrics = {
            {"Contacts", state.people.size()},
            {"Raw inputs", state.inputs.size()},
            {"Raw files", state.rawFiles}
        };
        int chartRow = lowerY + 2;
        for (std::size_t i = 0; i < metrics.size() && chartRow < lowerY + lowerHeight - 1; ++i) {
            const auto& metric = metrics[i];
            const std::size_t cells = metric.second == 0 ? 0 :
                std::max<std::size_t>(1, (metric.second * static_cast<std::size_t>(barWidth)) / maxRecords);
            std::string bar;
            for (std::size_t j = 0; j < std::min<std::size_t>(static_cast<std::size_t>(barWidth), cells); ++j)
                bar += "█";
            tuiColorPut(chartRow, x + 2, metric.first, labelWidth, kTuiMuted, kTuiRaised);
            tuiColorPut(chartRow, x + 2 + labelWidth, bar, barWidth,
                i == 1 ? kTuiBlue : kTuiGreen, kTuiRaised);
            tuiColorPut(chartRow, x + leftWidth - 7, std::to_string(metric.second), 5,
                kTuiIvory, kTuiRaised, true);
            ++chartRow;
        }

        int activityRow = lowerY + 2;
        const int activityLimit = lowerY + lowerHeight - 1;
        if (state.recentActivity.empty()) {
            tuiColorPut(activityRow, rightX + 2, "No commands in this session.", rightWidth - 4,
                kTuiMuted, kTuiRaised);
        } else {
            for (const auto& activity : state.recentActivity) {
                if (activityRow >= activityLimit) break;
                tuiColorPut(activityRow++, rightX + 2, "> " + activity, rightWidth - 4,
                    kTuiIvory, kTuiRaised);
            }
        }
    } else {
        const int statusY = std::min(y + height - 1, lowerY);
        if (statusY > cardY + cardHeight - 1) {
            tuiPut(statusY, x, std::string("STORAGE  ") +
                (paths.storageState.ok ? "READY" : "UNAVAILABLE"), width,
                paths.storageState.ok ? Tone::success : Tone::warning);
        }
    }

    if (!state.metricsError.empty()) {
        const int warningY = y + height - 1;
        if (warningY >= lowerY)
            tuiPut(warningY, x, "DATA WARNING  /  " + state.metricsError, width, Tone::warning);
    }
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

    if (width < 80 || height < 24) {
        std::cout << "\x1b[?25h";
        tuiSurfaceFill(1, 1, std::max(1, width), std::max(1, height), kTuiBackground);
        tuiPut(1, 1, "RDLIT requires a terminal of at least 80 columns x 24 rows.",
            std::max(1, width), Tone::warning);
        if (height > 1)
            tuiPut(2, 1, "Resize the terminal to continue.", std::max(1, width), Tone::muted);
        std::cout.flush();
        return;
    }

    const bool screenChanged = !hasFrame || width != previousWidth || height != previousHeight;
    if (screenChanged) {
        tuiSurfaceFill(1, 1, width, height, kTuiBackground);
        previousWidth = width;
        previousHeight = height;
        hasFrame = true;
    }

    std::cout << "\x1b[?25l";
    // Full RDLIT wordmark banner: preserve the supplied ASCII lettering exactly.
    tuiSurfaceFill(1, 1, width, 12, kTuiSurface);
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
    for (std::size_t i = 0; i < sizeof(logo) / sizeof(logo[0]); ++i)
        tuiColorPut(2 + static_cast<int>(i), 3, logo[i], width - 6,
            kTuiGreen, kTuiSurface, true);

    const std::string activeTab = std::string("[ ") + kTuiSections[state.section] + " ]";
    const int infoX = std::min(width - 25, 55);
    tuiColorPut(3, infoX, activeTab, std::max(12, width - infoX - 2),
        kTuiBackground, kTuiGreen, true);
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm localTime{};
#ifdef _WIN32
    localtime_s(&localTime, &now);
#else
    localtime_r(&now, &localTime);
#endif
    char clockText[16]{};
    std::strftime(clockText, sizeof(clockText), "%H:%M:%S", &localTime);
    const int clockX = std::max(infoX, width - 12);
    tuiColorPut(2, clockX, clockText, 10, kTuiIvory, kTuiRaised, true);
    tuiColorPut(6, infoX, "RDLIT  /  WORKSPACE", width - infoX - 2,
        kTuiIvory, kTuiSurface, true);
    tuiColorPut(8, infoX, "[F1] HELP  [F2] SEARCH", width - infoX - 2,
        kTuiMuted, kTuiSurface);
    const std::string pathLabel = "RDLIT://WORKSPACE/" + std::string(kTuiSections[state.section]);
    tuiColorPut(11, 3, "LOCATION  " + pathLabel, width - 6, kTuiBlue, kTuiBackground);

    const int contentY = 13;
    const int footerY = height - 3;
    const int contentHeight = footerY - contentY;
    const int leftWidth = std::max(20, std::min(25, width / 7));
    const bool showRightPanel = width >= 116;
    const int rightWidth = showRightPanel ? std::max(27, std::min(34, width / 5)) : 0;
    const int centerWidth = width - leftWidth - (showRightPanel ? rightWidth + 2 : 2);
    const int centerX = leftWidth + 2;
    const int rightX = centerX + centerWidth + 1;

    tuiSurfaceFill(1, contentY, leftWidth, contentHeight, kTuiSurface);
    tuiSurfaceFill(centerX, contentY, centerWidth, contentHeight, kTuiSurface);
    tuiBox(1, contentY, leftWidth, contentHeight, "WORKSPACE");
    tuiBox(centerX, contentY, centerWidth, contentHeight,
        state.result.empty() ? kTuiSections[state.section] : "COMMAND RESULT");

    const int statusHeight = std::max(8, contentHeight / 2);
    if (showRightPanel) {
        tuiSurfaceFill(rightX, contentY, rightWidth, statusHeight, kTuiSurface);
        tuiSurfaceFill(rightX, contentY + statusHeight, rightWidth,
            contentHeight - statusHeight, kTuiSurface);
        tuiBox(rightX, contentY, rightWidth, statusHeight, "SELECTION PREVIEW");
        tuiBox(rightX, contentY + statusHeight, rightWidth,
            contentHeight - statusHeight, "SESSION / ACTIVITY");
    }

    const int navWidth = leftWidth - 2;
    const std::vector<std::string> navHints = {
        "01  Overview", "02  Contacts", "03  Raw Inputs", "04  Review Queue",
        "05  Raw Data", "06  Local Model", "07  Storage", "08  Help", "09  Exit"
    };
    for (int i = 0; i < kTuiSectionCount; ++i) {
        const int row = contentY + 2 + i;
        if (row >= contentY + contentHeight - 2) break;
        const bool selected = i == state.section && !state.workspaceFocus;
        tuiPut(row, 2, navHints[static_cast<std::size_t>(i)], navWidth,
            selected ? Tone::accent : Tone::muted, selected);
    }
    tuiPut(contentY + contentHeight - 2, 2, "TAB  /  SWITCH FOCUS",
        navWidth, Tone::muted);

    std::vector<std::string> lines;
    if (!state.result.empty()) {
        lines.push_back("> " + state.resultTitle);
        lines.emplace_back();
        auto resultLines = tuiLines(state.result, std::max(12, centerWidth - 5));
        lines.insert(lines.end(), resultLines.begin(), resultLines.end());
    } else {
        switch (state.section) {
        case 0:
            break;
        case 1: {
            lines = {"CONTACT EXPLORER  /  RECORD TABLE",
                "Select a record and press Enter to inspect its dossier.", "",
                "#   NAME                                      RECORD ID",
                "--- ----------------------------------------- ----------------"};
            if (state.people.empty()) lines.push_back("No contacts stored.");
            const std::size_t visiblePeople = static_cast<std::size_t>(std::max(4, contentHeight - 7));
            const std::size_t firstPerson = state.selectedPerson >= visiblePeople
                ? state.selectedPerson - visiblePeople + 1 : 0;
            for (std::size_t i = firstPerson; i < state.people.size() &&
                 i < firstPerson + visiblePeople; ++i) {
                std::ostringstream tableRow;
                tableRow << (i == state.selectedPerson ? "> " : "  ")
                    << std::setw(2) << (i + 1) << "  "
                    << std::left << std::setw(41) << state.people[i].name
                    << " " << state.people[i].id;
                lines.push_back(tableRow.str());
            }
            if (state.people.size() > visiblePeople)
                lines.push_back("Showing " + std::to_string(firstPerson + 1) + "-" +
                    std::to_string(std::min(firstPerson + visiblePeople, state.people.size())) +
                    " of " + std::to_string(state.people.size()));
            break;
        }
        case 2: {
            lines = {"RAW INPUT EXPLORER  /  RECORD TABLE",
                "Committed source text and integrity metadata.", "",
                "#   INPUT ID                 STATE                 ORIGINAL SIZE",
                "--- ----------------------- --------------------- -------------"};
            if (state.inputs.empty()) lines.push_back("No raw inputs stored.");
            const std::size_t visibleInputs = static_cast<std::size_t>(std::max(4, contentHeight - 7));
            const std::size_t firstInput = state.selectedInput >= visibleInputs
                ? state.selectedInput - visibleInputs + 1 : 0;
            for (std::size_t i = firstInput; i < state.inputs.size() &&
                 i < firstInput + visibleInputs; ++i) {
                const auto& item = state.inputs[i];
                std::ostringstream tableRow;
                tableRow << (i == state.selectedInput ? "> " : "  ")
                    << std::setw(2) << (i + 1) << "  "
                    << std::left << std::setw(23) << item.id << " "
                    << std::setw(21) << item.processingState << " "
                    << item.originalBytes << " B";
                lines.push_back(tableRow.str());
            }
            if (state.inputs.size() > visibleInputs)
                lines.push_back("Showing " + std::to_string(firstInput + 1) + "-" +
                    std::to_string(std::min(firstInput + visibleInputs, state.inputs.size())) +
                    " of " + std::to_string(state.inputs.size()));
            break;
        }
        case 3:
            lines = {"HUMAN REVIEW QUEUE",
                "Review items remain under explicit human control.", "",
                "Press Enter to load the current queue (:review list)."};
            break;
        case 4:
            lines = {"RAW DATA INVENTORY",
                "Files: " + std::to_string(state.rawFiles), "",
                "Root: " + pathToUtf8(paths.storage.rawData), "",
                "Press Enter to scan the inventory. File contents are not opened."};
            break;
        case 5:
            lines = {"LOCAL AI CONFIGURATION",
                "Backend : " + paths.aiBackend,
                "Model   : " + paths.aiModel,
                "Enabled : " + std::string(paths.aiEnabled ? "yes" : "no"),
                "Status  : " + std::string(state.aiReady ? "READY" : "NOT CONNECTED"), "",
                "Inference endpoint is loopback-only. No remote API is configured.",
                "Press Enter to inspect full model configuration."};
            break;
        case 6:
            lines = {"FILESYSTEM STORAGE",
                "State : " + std::string(paths.storageState.ok ? "READY" : "UNAVAILABLE"),
                "Root  : " + pathToUtf8(paths.storage.root), "",
                "Personas       : " + pathToUtf8(paths.storage.persons),
                "Raw Data       : " + pathToUtf8(paths.storage.rawData),
                "Raw Inbox      : " + pathToUtf8(paths.storage.rawInbox),
                "Organizaciones : " + pathToUtf8(paths.storage.organizations),
                "Registro       : " + pathToUtf8(paths.storage.registry), "",
                "Press Enter to inspect storage status."};
            break;
        case 7:
            lines = {"KEYBOARD", "Up / Down  : move through the active panel",
                "Tab        : switch between navigation and workspace",
                "Enter      : open section or selected record",
                "F1         : help", "F2         : search contacts",
                "F3         : multiline raw capture", "F5         : refresh system and storage metrics",
                "PgUp/PgDn  : page through command results",
                "Left/Right : move command cursor; Home/End: start/end",
                "Delete     : remove character after command cursor",
                "Type       : command or raw text in the RDLIT> bar",
                "Esc        : clear the command line", "",
                "Existing commands remain available. Use :help for the full reference."};
            break;
        case 8:
            lines = {"EXIT RDLIT", "Press Enter to close the terminal session.", "",
                "No data is deleted when the application exits."};
            break;
        default:
            break;
        }
    }

    if (!state.metricsError.empty() && state.section != 0) {
        lines.emplace_back();
        lines.push_back("DATA WARNING: " + state.metricsError);
    }

    const int bodyX = centerX + 2;
    const int bodyY = contentY + 2;
    const int bodyWidth = std::max(10, centerWidth - 4);
    const int lastRow = contentY + contentHeight - 2;
    if (state.result.empty() && state.section == 0) {
        tuiDrawOverview(state, paths, bodyX, bodyY, bodyWidth, lastRow - bodyY);
    } else {
        std::vector<std::string> displayLines;
        for (const auto& sourceLine : lines) {
            const auto wrapped = tuiLines(sourceLine, bodyWidth);
            if (wrapped.empty()) displayLines.emplace_back();
            else displayLines.insert(displayLines.end(), wrapped.begin(), wrapped.end());
        }

        int row = bodyY;
        const std::size_t availableRows = static_cast<std::size_t>(std::max(0, lastRow - row));
        if (!state.result.empty()) {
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
                else if (line.find("NOT CONNECTED") != std::string::npos ||
                         line.find("UNAVAILABLE") != std::string::npos) tone = Tone::warning;
                else if (line.rfind("> ", 0) == 0) tone = Tone::accent;
                tuiPut(row++, bodyX, line, bodyWidth, tone);
            }
            if (displayLines.size() > availableRows && availableRows > 0) {
                const std::string hint = "LINES " + std::to_string(state.resultScroll + 1) + "-" +
                    std::to_string(end) + " OF " + std::to_string(displayLines.size()) +
                    "  /  PGUP PGDN";
                tuiPut(lastRow - 1, bodyX, hint, bodyWidth, Tone::muted);
            }
        } else {
            for (const auto& line : displayLines) {
                if (row >= lastRow) break;
                Tone tone = Tone::primary;
                if (line.find("READY") != std::string::npos) tone = Tone::success;
                else if (line.find("NOT CONNECTED") != std::string::npos ||
                         line.find("UNAVAILABLE") != std::string::npos) tone = Tone::warning;
                else if (line.find("RECORD TABLE") != std::string::npos ||
                         line == "KEYBOARD" || line == "FILESYSTEM STORAGE" ||
                         line == "RAW DATA INVENTORY") tone = Tone::accent;
                else if (line.rfind("---", 0) == 0) tone = Tone::muted;
                const bool selectedRow = (state.section == 1 || state.section == 2) &&
                    line.rfind("> ", 0) == 0;
                tuiPut(row++, bodyX, line, bodyWidth, tone, selectedRow);
            }
        }
    }

    if (showRightPanel) {
        const int sx = rightX + 2;
        const int sw = rightWidth - 4;
        int sy = contentY + 2;
        std::vector<std::pair<std::string, Tone>> preview;
        if (state.section == 1 && state.selectedPerson < state.people.size()) {
            const auto& person = state.people[state.selectedPerson];
            preview = {
                {"NAME  " + person.name, Tone::accent},
                {"ID  " + person.id, Tone::info},
                {"EMAIL  " + (person.email.empty() ? std::string("—") : person.email), Tone::primary},
                {"CREATED  " + (person.createdUtc.empty() ? std::string("—") : person.createdUtc), Tone::muted},
                {"UPDATED  " + (person.updatedUtc.empty() ? std::string("—") : person.updatedUtc), Tone::muted}
            };
        } else if (state.section == 2 && state.selectedInput < state.inputs.size()) {
            const auto& item = state.inputs[state.selectedInput];
            preview = {
                {"INPUT  " + item.id, Tone::accent},
                {"KIND  " + item.kind, Tone::info},
                {"SOURCE  " + item.source, Tone::primary},
                {"STATE  " + item.processingState, Tone::success},
                {"SIZE  " + std::to_string(item.originalBytes) + " B", Tone::muted},
                {"REDACTIONS  " + std::to_string(item.redactionCount), Tone::muted}
            };
        } else {
            preview = {
                {"STORAGE  " + std::string(paths.storageState.ok ? "READY" : "ERROR"),
                    paths.storageState.ok ? Tone::success : Tone::warning},
                {"CONTACTS  " + std::to_string(state.people.size()), Tone::primary},
                {"RAW INPUTS  " + std::to_string(state.inputs.size()), Tone::primary},
                {"RAW FILES  " + std::to_string(state.rawFiles), Tone::primary},
                {"LOCAL MODEL  " + std::string(state.aiReady ? "READY" : "OFFLINE"),
                    state.aiReady ? Tone::success : Tone::warning}
            };
        }
        for (const auto& item : preview) {
            if (sy >= contentY + statusHeight - 1) break;
            tuiPut(sy++, sx, item.first, sw, item.second);
        }

        int ay = contentY + statusHeight + 2;
        for (const auto& activity : state.recentActivity) {
            if (ay >= contentY + contentHeight - 1) break;
            tuiPut(ay++, sx, "> " + activity, sw, Tone::accent);
        }
        const std::vector<std::string> actions = {
            "F1 HELP  /  F2 SEARCH", "F3 CAPTURE  /  F5 REFRESH", "TAB FOCUS  /  ENTER OPEN"
        };
        for (const auto& action : actions) {
            if (ay >= contentY + contentHeight - 1) break;
            tuiPut(ay++, sx, action, sw, Tone::muted);
        }
    }

    tuiSurfaceFill(1, footerY, width, 3, kTuiSurface);
    std::string divider;
    divider.reserve(static_cast<std::size_t>(width) * 3);
    for (int i = 0; i < width; ++i) divider += "─";
    tuiPut(footerY, 1, divider, width, Tone::muted);
    const std::string commandLine = state.command.empty() && !state.editingCommand
        ? "COMMAND  >  Type a command or enter raw text"
        : "COMMAND  >  " + state.command;
    tuiColorPut(footerY + 1, 3, commandLine, width - 5,
        kTuiIvory, kTuiSurface, true);
    tuiColorPut(footerY + 2, 3,
        "F1 HELP   F2 SEARCH   F3 CAPTURE   F5 REFRESH   TAB FOCUS   ENTER OPEN   PGUP/PGDN SCROLL   ESC CLEAR",
        width - 6, kTuiMuted, kTuiSurface);

    if (state.editingCommand) {
        const std::string beforeCursor = state.command.substr(0, state.commandCursor);
        std::cout << "\x1b[?25h\x1b[" << footerY + 1 << ';'
            << std::min(width - 2, 14 + tuiColumns(beforeCursor)) << 'H';
    } else {
        std::cout << "\x1b[?25l";
    }

    if (state.modalOpen) {
        const int modalWidth = std::min(centerWidth - 4, std::max(42, width / 2));
        const int modalHeight = std::min(
            static_cast<int>(state.modalLines.size()) + 4, contentHeight - 2);
        const int modalX = centerX + std::max(1, (centerWidth - modalWidth) / 2);
        const int modalY = contentY + std::max(1, (contentHeight - modalHeight) / 2);
        tuiSurfaceFill(modalX + 1, modalY + 1, modalWidth - 2, modalHeight - 2, kTuiRaised);
        tuiBox(modalX, modalY, modalWidth, modalHeight, state.modalTitle);
        int modalRow = modalY + 2;
        for (const auto& modalLine : state.modalLines) {
            if (modalRow >= modalY + modalHeight - 1) break;
            const bool confirm = modalLine.find("Confirm") != std::string::npos;
            tuiColorPut(modalRow++, modalX + 2, modalLine, modalWidth - 4,
                confirm ? kTuiAmber : kTuiIvory, kTuiRaised, confirm);
        }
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
                tuiRunCommand(state, paths, command);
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
                if (state.workspaceFocus && state.section == 1 && !state.people.empty())
                    state.selectedPerson = state.selectedPerson == 0 ? 0 : state.selectedPerson - 1;
                else if (state.workspaceFocus && state.section == 2 && !state.inputs.empty())
                    state.selectedInput = state.selectedInput == 0 ? 0 : state.selectedInput - 1;
                else if (!state.workspaceFocus) {
                    state.section = (state.section + kTuiSectionCount - 1) % kTuiSectionCount;
                    state.result.clear(); state.resultTitle.clear();
                }
                break;
            case 80:
                if (state.editingCommand) break;
                if (!state.result.empty()) { ++state.resultScroll; break; }
                if (state.workspaceFocus && state.section == 1 && !state.people.empty())
                    state.selectedPerson = std::min(state.selectedPerson + 1, state.people.size() - 1);
                else if (state.workspaceFocus && state.section == 2 && !state.inputs.empty())
                    state.selectedInput = std::min(state.selectedInput + 1, state.inputs.size() - 1);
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
                const std::string query = tuiPrompt("Search contacts: ");
                if (!query.empty()) {
                    std::string escaped;
                    for (char c : query) {
                        if (c == '\\' || c == '"') escaped.push_back('\\');
                        escaped.push_back(c);
                    }
                    tuiRunCommand(state, paths, ":person search \"" + escaped + "\"");
                }
                break;
            }
            case 61: tuiRunCommand(state, paths, ":capture"); break; // F3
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
            } else {
                state.workspaceFocus = false;
            }
            continue;
        }
        if (key == 13) {
            if (state.editingCommand) {
                const std::string command = state.command;
                tuiRunCommand(state, paths, command);
            } else if (state.workspaceFocus && state.section == 1 && !state.people.empty()) {
                tuiRunCommand(state, paths, ":person show " + state.people[state.selectedPerson].id);
            } else if (state.workspaceFocus && state.section == 2 && !state.inputs.empty()) {
                tuiRunCommand(state, paths, ":input show " + state.inputs[state.selectedInput].id);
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
