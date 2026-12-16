// src/spell/native.cpp — the platform's spell checker behind spell::Checker
//
// macOS: NSSpellChecker, called through the Objective-C runtime's C API (as
// mayag's Cocoa window is), so this stays a plain C++ file. NSString counts
// in UTF-16 units; the ranges are mapped to and from UTF-8 bytes here.
//
// Elsewhere: Enchant 2, opened with dlopen() so ircpp neither needs it to
// build nor to run; when it isn't installed spelling is simply off.

#include <ircpp/spell/spell.hpp>

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <type_traits>
#include <vector>

#if defined(__APPLE__)
#include <objc/message.h>
#include <objc/runtime.h>
extern "C" void* objc_autoreleasePoolPush(void);
extern "C" void objc_autoreleasePoolPop(void*);
#endif
#if !defined(_WIN32)
#include <dlfcn.h>
#include <sys/types.h>
#endif

namespace ircpp::spell {

namespace {

/// Where each UTF-16 unit of `text` starts, in bytes (and the end, last).
[[maybe_unused]] std::vector<int> utf16_bytes(std::string_view text) {
    std::vector<int> at;
    at.reserve(text.size() + 1);
    for (std::size_t i = 0; i < text.size();) {
        const auto [cp, n] = detail::decode(text, i);
        at.push_back(static_cast<int>(i));
        if (cp >= 0x10000) at.push_back(static_cast<int>(i));   // a surrogate pair: two units
        i += static_cast<std::size_t>(n);
    }
    at.push_back(static_cast<int>(text.size()));
    return at;
}
/// The UTF-16 unit at byte `b` (the first unit at or after it).
[[maybe_unused]] long unit_of(const std::vector<int>& at, int b) {
    return static_cast<long>(std::ranges::lower_bound(at, b) - at.begin());
}

#if defined(__APPLE__)

struct NSRange_ { unsigned long location, length; };

template <class Ret, class... Args>
Ret msg(id self, const char* op, Args... args) {
    using Fn = Ret (*)(id, SEL, Args...);
    return reinterpret_cast<Fn>(&objc_msgSend)(self, sel_registerName(op), args...);
}
id cls(const char* name) { return reinterpret_cast<id>(objc_getClass(name)); }
id ns(std::string_view s) {
    const std::string owned{s};
    return msg<id>(cls("NSString"), "stringWithUTF8String:", owned.c_str());
}
std::string str(id s) {
    if (s == nullptr) return {};
    const char* c = msg<const char*>(s, "UTF8String");
    return c ? std::string{c} : std::string{};
}
std::vector<std::string> strings(id array) {
    std::vector<std::string> v;
    if (array == nullptr) return v;
    const unsigned long n = msg<unsigned long>(array, "count");
    for (unsigned long i = 0; i < n; ++i) v.push_back(str(msg<id>(array, "objectAtIndex:", i)));
    return v;
}

/// An autorelease pool for the length of a scope.
struct Pool {
    void* p = objc_autoreleasePoolPush();
    ~Pool() { objc_autoreleasePoolPop(p); }
    Pool() = default;
    Pool(const Pool&) = delete;
    Pool& operator=(const Pool&) = delete;
};

class MacChecker final : public Checker {
public:
    MacChecker() {
        Pool pool;
        if (cls("NSSpellChecker") == nullptr) return;
        checker_ = msg<id>(cls("NSSpellChecker"), "sharedSpellChecker");
        if (checker_ == nullptr) return;
        checker_ = msg<id>(checker_, "retain");
        tag_ = msg<long>(cls("NSSpellChecker"), "uniqueSpellDocumentTag");
        // we choose the language per line: the checker's own "any language
        // will do" lets "teh" through (it's Indonesian for tea)
        msg<void>(checker_, "setAutomaticallyIdentifiesLanguages:", static_cast<BOOL>(false));
        available_ = strings(msg<id>(checker_, "availableLanguages"));
        // the languages you read, in your order (System Settings → Language & Region)
        for (std::string p : strings(msg<id>(cls("NSLocale"), "preferredLanguages"))) {
            std::ranges::replace(p, '-', '_');
            if (std::string d = dictionary_for(p); !d.empty() && !std::ranges::contains(preferred_, d)) preferred_.push_back(std::move(d));
        }
        if (preferred_.empty()) preferred_.push_back(dictionary_for("en").empty() ? std::string{"en"} : dictionary_for("en"));
    }
    ~MacChecker() override {
        if (checker_ == nullptr) return;
        Pool pool;
        msg<void>(checker_, "closeSpellDocumentWithTag:", tag_);
        msg<void>(checker_, "release");
    }
    MacChecker(const MacChecker&) = delete;
    MacChecker& operator=(const MacChecker&) = delete;

    [[nodiscard]] std::string name() const override { return "macOS"; }
    [[nodiscard]] bool available() const override { return checker_ != nullptr; }
    [[nodiscard]] std::vector<std::string> languages() override { return available_; }
    void set_language(std::string_view code) override {
        lang_ = std::string{code};
        if (!lang_.empty() && !std::ranges::contains(available_, lang_)) lang_.clear();
        last_text_.clear();
    }
    [[nodiscard]] std::vector<Range> check(std::string_view text, std::span<const Range> words) override {
        std::vector<Range> bad;
        if (checker_ == nullptr || words.empty()) return bad;
        Pool pool;
        id s = ns(text);
        if (s == nullptr) return bad;   // not UTF-8
        const std::vector<int> at = utf16_bytes(text);
        const long units = static_cast<long>(at.size()) - 1;
        id lang = ns(language_for(text, words));
        long start = 0;
        for (int guard = 0; guard < 256 && start < units; ++guard) {
            long count = 0;
            const NSRange_ r = msg<NSRange_>(checker_, "checkSpellingOfString:startingAt:language:wrap:inSpellDocumentWithTag:wordCount:",
                                             s, start, lang, static_cast<BOOL>(false), tag_, &count);
            if (r.length == 0 || r.location >= static_cast<unsigned long>(LONG_MAX) || static_cast<long>(r.location) < start) break;
            const long end = static_cast<long>(r.location + r.length);
            if (end > units) break;
            const int b0 = at[r.location], b1 = at[static_cast<std::size_t>(end)];
            // only the words picked for checking, with their own bounds
            for (const Range& w : words)
                if (w.first < b1 && b0 < w.second && !std::ranges::contains(bad, w)) bad.push_back(w);
            start = end;
        }
        return bad;
    }
    [[nodiscard]] std::vector<std::string> suggest(std::string_view text, Range w) override {
        if (checker_ == nullptr) return {};
        Pool pool;
        id s = ns(text);
        if (s == nullptr) return {};
        const std::vector<int> at = utf16_bytes(text);
        const long a = unit_of(at, w.first), b = unit_of(at, w.second);
        const NSRange_ r{static_cast<unsigned long>(a), static_cast<unsigned long>(b - a)};
        const Range one[] = {w};
        id lang = ns(last_text_ == text ? last_lang_ : language_for(text, one));
        return strings(msg<id>(checker_, "guessesForWordRange:inString:language:inSpellDocumentWithTag:", r, s, lang, tag_));
    }
    void learn(std::string_view word) override {
        if (checker_ == nullptr) return;
        Pool pool;
        msg<void>(checker_, "learnWord:", ns(word));
    }
    void ignore(std::string_view word) override {
        if (checker_ == nullptr) return;
        Pool pool;
        msg<void>(checker_, "ignoreWord:inSpellDocumentWithTag:", ns(word), tag_);
    }

private:
    /// The installed dictionary for a language ("en_IN" -> en_IN, else en,
    /// else the first en_*; "" none).
    [[nodiscard]] std::string dictionary_for(std::string_view code) const {
        if (std::ranges::contains(available_, code)) return std::string{code};
        const std::string base{code.substr(0, code.find('_'))};
        if (std::ranges::contains(available_, base)) return base;
        for (const std::string& a : available_) if (a.starts_with(base + "_")) return a;
        return {};
    }
    /// The language to check a line in: the one chosen in Settings; else
    /// what NLLanguageRecognizer reads in its words (sure enough, and surer
    /// still for a language you don't use); else your first language.
    [[nodiscard]] std::string language_for(std::string_view text, std::span<const Range> words) {
        if (!lang_.empty()) return lang_;
        if (text == last_text_) return last_lang_;
        std::string pick = preferred_.front();
        if (words.size() >= 3 && cls("NLLanguageRecognizer") != nullptr) {
            std::string just;   // the words alone: no nicks, links or commands to confuse it
            for (const Range& w : words) just.append(text.substr(static_cast<std::size_t>(w.first), static_cast<std::size_t>(w.second - w.first))).push_back(' ');
            id rec = msg<id>(msg<id>(cls("NLLanguageRecognizer"), "alloc"), "init");
            msg<void>(rec, "processString:", ns(just));
            id best = msg<id>(rec, "dominantLanguage");
            double sure = 0;
            if (best != nullptr)
                if (id p = msg<id>(msg<id>(rec, "languageHypothesesWithMaximum:", 1ul), "objectForKey:", best)) sure = msg<double>(p, "doubleValue");
            const std::string code = str(best);
            const std::string base = code.substr(0, code.find_first_of("-_"));
            std::string d;
            for (const std::string& p : preferred_) if (p.substr(0, p.find('_')) == base) { d = p; break; }   // your en_IN over en
            // one of yours needs less certainty than a language you don't use
            if (sure >= (d.empty() ? 0.8 : 0.5)) {
                if (d.empty()) d = dictionary_for(base);
                if (!d.empty()) pick = d;
            }
            msg<void>(rec, "release");
            if (std::getenv("IRCPP_SPELL_TRACE") != nullptr)
                std::fprintf(stderr, "spell: %s (%.2f) -> %s; yours: %s\n", str(best).c_str(), sure, pick.c_str(), preferred_.front().c_str());
        }
        last_text_ = std::string{text};
        last_lang_ = pick;
        return pick;
    }

    id checker_ = nullptr;
    long tag_ = 0;
    std::string lang_;                       ///< chosen in Settings ("": per line)
    std::vector<std::string> available_, preferred_;
    std::string last_text_, last_lang_;      ///< the last line's language
};

#endif  // __APPLE__

#if !defined(_WIN32)

/// Enchant 2, if its library can be opened.
class EnchantChecker final : public Checker {
public:
    EnchantChecker() {
        for (const char* path : {"libenchant-2.so.2", "libenchant-2.so", "libenchant-2.dylib", "/opt/homebrew/lib/libenchant-2.dylib",
                                 "/usr/local/lib/libenchant-2.dylib"})
            if ((lib_ = dlopen(path, RTLD_NOW | RTLD_LOCAL)) != nullptr) break;
        if (lib_ == nullptr) return;
        const auto sym = [&](auto& fn, const char* name) {
            fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(dlsym(lib_, name));
            return fn != nullptr;
        };
        const bool ok = sym(broker_init_, "enchant_broker_init") && sym(broker_free_, "enchant_broker_free")
                     && sym(request_, "enchant_broker_request_dict") && sym(free_dict_, "enchant_broker_free_dict")
                     && sym(exists_, "enchant_broker_dict_exists") && sym(list_, "enchant_broker_list_dicts")
                     && sym(check_, "enchant_dict_check") && sym(suggest_, "enchant_dict_suggest")
                     && sym(free_list_, "enchant_dict_free_string_list") && sym(add_, "enchant_dict_add")
                     && sym(session_, "enchant_dict_add_to_session");
        if (!ok || (broker_ = broker_init_()) == nullptr) return;
        set_language("");
    }
    ~EnchantChecker() override {
        if (broker_ != nullptr) {
            if (dict_ != nullptr) free_dict_(broker_, dict_);
            broker_free_(broker_);
        }
        if (lib_ != nullptr) dlclose(lib_);
    }
    EnchantChecker(const EnchantChecker&) = delete;
    EnchantChecker& operator=(const EnchantChecker&) = delete;

    [[nodiscard]] std::string name() const override { return "Enchant"; }
    [[nodiscard]] bool available() const override { return dict_ != nullptr; }
    [[nodiscard]] std::vector<std::string> languages() override {
        std::vector<std::string> v;
        if (broker_ == nullptr) return v;
        list_(broker_, [](const char* tag, const char*, const char*, const char*, void* data) {
            auto& out = *static_cast<std::vector<std::string>*>(data);
            if (tag != nullptr && !std::ranges::contains(out, std::string{tag})) out.emplace_back(tag);
        }, &v);
        std::ranges::sort(v);
        return v;
    }
    void set_language(std::string_view code) override {
        if (broker_ == nullptr) return;
        std::vector<std::string> tries;
        if (!code.empty()) tries.emplace_back(code);
        // automatic: the locale's language ("en_GB.UTF-8" -> en_GB, en), then English
        for (const char* var : {"LC_ALL", "LC_MESSAGES", "LANG"})
            if (const char* v = std::getenv(var); v != nullptr && *v != '\0' && std::string_view{v} != "C" && std::string_view{v} != "POSIX") {
                std::string l{v};
                l = l.substr(0, l.find_first_of(".@"));
                tries.push_back(l);
                tries.push_back(l.substr(0, l.find('_')));
                break;
            }
        tries.emplace_back("en_US");
        tries.emplace_back("en");
        for (const std::string& t : tries)
            if (!t.empty() && exists_(broker_, t.c_str()) != 0) {
                if (void* d = request_(broker_, t.c_str())) {
                    if (dict_ != nullptr) free_dict_(broker_, dict_);
                    dict_ = d;
                    return;
                }
            }
    }
    [[nodiscard]] std::vector<Range> check(std::string_view text, std::span<const Range> words) override {
        std::vector<Range> bad;
        if (dict_ == nullptr) return bad;
        for (const Range& w : words)
            if (check_(dict_, text.data() + w.first, static_cast<ssize_t>(w.second - w.first)) > 0) bad.push_back(w);
        return bad;
    }
    [[nodiscard]] std::vector<std::string> suggest(std::string_view text, Range w) override {
        std::vector<std::string> v;
        if (dict_ == nullptr) return v;
        std::size_t n = 0;
        char** list = suggest_(dict_, text.data() + w.first, static_cast<ssize_t>(w.second - w.first), &n);
        for (std::size_t i = 0; list != nullptr && i < n; ++i) v.emplace_back(list[i]);
        if (list != nullptr) free_list_(dict_, list);
        return v;
    }
    void learn(std::string_view w) override { if (dict_ != nullptr) add_(dict_, w.data(), static_cast<ssize_t>(w.size())); }
    void ignore(std::string_view w) override { if (dict_ != nullptr) session_(dict_, w.data(), static_cast<ssize_t>(w.size())); }

private:
    using ListFn = void (*)(const char*, const char*, const char*, const char*, void*);
    void* lib_ = nullptr;
    void* broker_ = nullptr;
    void* dict_ = nullptr;
    void* (*broker_init_)() = nullptr;
    void (*broker_free_)(void*) = nullptr;
    void* (*request_)(void*, const char*) = nullptr;
    void (*free_dict_)(void*, void*) = nullptr;
    int (*exists_)(void*, const char*) = nullptr;
    void (*list_)(void*, ListFn, void*) = nullptr;
    int (*check_)(void*, const char*, ssize_t) = nullptr;
    char** (*suggest_)(void*, const char*, ssize_t, std::size_t*) = nullptr;
    void (*free_list_)(void*, char**) = nullptr;
    void (*add_)(void*, const char*, ssize_t) = nullptr;
    void (*session_)(void*, const char*, ssize_t) = nullptr;
};

#endif  // !_WIN32

}  // namespace

std::unique_ptr<Checker> make_native() {
#if defined(__APPLE__)
    if (auto mac = std::make_unique<MacChecker>(); mac->available()) return mac;
#endif
#if !defined(_WIN32)
    if (auto en = std::make_unique<EnchantChecker>(); en->available()) return en;
#endif
    return std::make_unique<Off>();
}

}  // namespace ircpp::spell
