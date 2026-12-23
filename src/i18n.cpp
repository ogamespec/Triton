#include "i18n.h"

#include <SDL3/SDL.h>

#include <cctype>
#include <sstream>
#include <unordered_map>

namespace triton {

namespace {

struct StringHash {
    using is_transparent = void;
    size_t operator()(std::string_view s) const noexcept { return std::hash<std::string_view>{}(s); }
};

struct StringEqual {
    using is_transparent = void;
    bool operator()(std::string_view a, std::string_view b) const noexcept { return a == b; }
};

using Catalog = std::unordered_map<std::string, std::string, StringHash, StringEqual>;

Catalog catalogs_[LANG_COUNT];
Lang current_ = Lang::Russian;
bool loaded_ = false;
unsigned revision_ = 1;

const char* kCodes[LANG_COUNT] = {"ru", "en", "de", "kk", "zh"};
const char* kNativeNames[LANG_COUNT] = {"Русский", "English", "Deutsch", "Қазақша", "中文"};
const char* kShortLabels[LANG_COUNT] = {"RU", "EN", "DE", "KK", "中文"};

std::string decodeField(std::string_view field) {
    std::string out;
    out.reserve(field.size());
    for (size_t i = 0; i < field.size(); ++i) {
        char c = field[i];
        if (c != '\\' || i + 1 >= field.size()) {
            out.push_back(c);
            continue;
        }
        char next = field[++i];
        switch (next) {
            case 'n': out.push_back('\n'); break;
            case 't': out.push_back('\t'); break;
            case 'r': out.push_back('\r'); break;
            case '\\': out.push_back('\\'); break;
            default:
                out.push_back('\\');
                out.push_back(next);
                break;
        }
    }
    return out;
}

void splitTabs(std::string_view line, std::string_view out[5], int& count) {
    count = 0;
    size_t start = 0;
    while (start <= line.size()) {
        size_t tab = line.find('\t', start);
        if (count < 5) out[count] = line.substr(start, tab == std::string_view::npos ? line.size() - start : tab - start);
        ++count;
        if (tab == std::string_view::npos) break;
        start = tab + 1;
    }
}

}  // namespace

void initI18n(const std::string& assetDir) {
    for (auto& catalog : catalogs_) catalog.clear();
    loaded_ = false;

    std::string dir = assetDir;
    if (!dir.empty() && dir.back() != '/' && dir.back() != '\\') dir.push_back('/');
    const std::string path = dir + "i18n/strings.tsv";
    // SDL_LoadFile goes through SDL_IOFromFile, so the catalog is readable both
    // from disk on desktop and from inside the APK on Android.
    size_t fsize = 0;
    void* raw = SDL_LoadFile(path.c_str(), &fsize);
    if (!raw) {
        SDL_Log("TRITON: localization catalog missing: %s", path.c_str());
        ++revision_;
        return;
    }
    std::string data(static_cast<const char*>(raw), fsize);
    SDL_free(raw);
    std::istringstream in(data);

    std::string line;
    int loadedLines = 0;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF) {
            line.erase(0, 3);
        }
        if (line.empty() || line[0] == '#') continue;
        std::string_view fields[5];
        int count = 0;
        splitTabs(line, fields, count);
        if (count != 5) {
            SDL_Log("TRITON: malformed localization row (%d columns)", count);
            continue;
        }
        std::string key = decodeField(fields[0]);
        if (key.empty()) continue;
        for (int i = 1; i < LANG_COUNT; ++i) {
            std::string value = decodeField(fields[i]);
            if (!value.empty()) catalogs_[i].emplace(key, std::move(value));
        }
        ++loadedLines;
    }
    loaded_ = loadedLines > 0;
    ++revision_;
    SDL_Log("TRITON: loaded %d localization strings", loadedLines);
}

void setI18nLanguage(Lang lang) {
    int index = static_cast<int>(lang);
    if (index < 0 || index >= LANG_COUNT) index = 0;
    if (static_cast<int>(current_) != index) {
        current_ = static_cast<Lang>(index);
        ++revision_;
    }
}

Lang i18nLanguage() { return current_; }
int i18nLanguageIndex() { return static_cast<int>(current_); }

const char* languageCode(Lang lang) {
    int index = static_cast<int>(lang);
    return (index >= 0 && index < LANG_COUNT) ? kCodes[index] : kCodes[0];
}

const char* languageNativeName(Lang lang) {
    int index = static_cast<int>(lang);
    return (index >= 0 && index < LANG_COUNT) ? kNativeNames[index] : kNativeNames[0];
}

const char* languageShortLabel(Lang lang) {
    int index = static_cast<int>(lang);
    return (index >= 0 && index < LANG_COUNT) ? kShortLabels[index] : kShortLabels[0];
}

Lang languageFromCode(std::string_view code) {
    std::string lower;
    lower.reserve(code.size());
    for (char c : code) lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    code = lower;
    size_t cut = code.find_first_of("-_");
    if (cut != std::string_view::npos) code = code.substr(0, cut);
    for (int i = 0; i < LANG_COUNT; ++i) {
        if (code == kCodes[i]) return static_cast<Lang>(i);
    }
    if (code == "kz") return Lang::Kazakh;
    if (code == "cn") return Lang::Chinese;
    if (code == "russian") return Lang::Russian;
    return Lang::Russian;
}

Lang detectSystemLanguage() {
    int count = 0;
    SDL_Locale** locales = SDL_GetPreferredLocales(&count);
    if (!locales) return Lang::Russian;
    Lang result = Lang::Russian;
    for (int i = 0; i < count && locales[i]; ++i) {
        std::string_view language = locales[i]->language ? locales[i]->language : "";
        // Take the primary subtag ("de-DE" / "zh_CN" → "de" / "zh").
        size_t cut = language.find_first_of("-_");
        if (cut != std::string_view::npos) language = language.substr(0, cut);
        if (language == "de") { result = Lang::German; break; }
        if (language == "kk") { result = Lang::Kazakh; break; }
        if (language == "zh") { result = Lang::Chinese; break; }
        if (language == "en") { result = Lang::English; break; }
        if (language == "ru") { result = Lang::Russian; break; }
    }
    SDL_free(locales);
    return result;
}

std::string tr(std::string_view source) {
    if (!loaded_ || source.empty() || current_ == Lang::Russian) return std::string(source);
    const Catalog& catalog = catalogs_[static_cast<int>(current_)];
    auto it = catalog.find(source);
    if (it == catalog.end()) return std::string(source);
    return it->second;
}

const char* trc(std::string_view source) {
    if (!loaded_ || source.empty() || current_ == Lang::Russian) return source.data();
    const Catalog& catalog = catalogs_[static_cast<int>(current_)];
    auto it = catalog.find(source);
    if (it == catalog.end()) return source.data();
    return it->second.c_str();
}

bool i18nCatalogLoaded() { return loaded_; }
unsigned i18nRevision() { return revision_; }

}  // namespace triton
