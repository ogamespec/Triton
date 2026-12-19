#pragma once

#include <string>
#include <string_view>

namespace triton {

// Supported interface languages. Russian is the source language used as the
// lookup key in assets/i18n/strings.tsv; the other four are translated.
enum class Lang : int { Russian = 0, English, German, Kazakh, Chinese, Count };

constexpr int LANG_COUNT = static_cast<int>(Lang::Count);

// Loads assets/i18n/strings.tsv from the directory that contains the asset
// folders (the same directory passed to Gfx::init). Safe to call again.
void initI18n(const std::string& assetDir);
void setI18nLanguage(Lang lang);
Lang i18nLanguage();
int i18nLanguageIndex();
const char* languageCode(Lang lang);
const char* languageNativeName(Lang lang);
const char* languageShortLabel(Lang lang);
Lang languageFromCode(std::string_view code);
Lang detectSystemLanguage();

// Translation lookup. The key is the Russian source string. When no catalog is
// loaded or the key is unknown, the source string is returned unchanged.
std::string tr(std::string_view source);
// Same as tr() but returns a stable pointer. Intended for string literals.
const char* trc(std::string_view source);
bool i18nCatalogLoaded();
// Increments whenever the catalog or the active language changes, so data
// caches can rebuild their localized copies.
unsigned i18nRevision();

}  // namespace triton
