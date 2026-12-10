#include "Data/ProtoSchema.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>

namespace PacketHelper::UI::Proto {

namespace {

    enum class TokKind : std::uint8_t {
        Eof = 0,
        Ident,
        Int,
        Str,
        Sym,
    };

    struct Token {
        TokKind     kind{TokKind::Eof};
        std::string text;
        int         line{1};
    };

    class Lexer {
    public:
        explicit Lexer(const std::string_view src) : mSrc(src) {}

        Token next() {
            skipWsAndComments();
            if (mPos >= mSrc.size()) {
                return {TokKind::Eof, {}, mLine};
            }
            const int  tokLine = mLine;
            const char ch      = mSrc[mPos];

            if (ch == '"' || ch == '\'') {
                const char quote = ch;
                ++mPos;
                std::string s;
                while (mPos < mSrc.size() && mSrc[mPos] != quote) {
                    if (mSrc[mPos] == '\\' && mPos + 1 < mSrc.size()) {
                        ++mPos;
                    }
                    if (mSrc[mPos] == '\n') {
                        ++mLine;
                    }
                    s.push_back(mSrc[mPos++]);
                }
                if (mPos < mSrc.size()) {
                    ++mPos;
                }
                return {TokKind::Str, std::move(s), tokLine};
            }

            if (std::isdigit(static_cast<unsigned char>(ch)) ||
                (ch == '-' && mPos + 1 < mSrc.size() && std::isdigit(static_cast<unsigned char>(mSrc[mPos + 1])))) {
                const std::size_t start = mPos++;
                while (mPos < mSrc.size()) {
                    const unsigned char c = static_cast<unsigned char>(mSrc[mPos]);
                    if (std::isalnum(c) || c == '_' || c == '.' || c == '+' || c == '-') {
                        ++mPos;
                    } else {
                        break;
                    }
                }
                return {TokKind::Int, std::string(mSrc.substr(start, mPos - start)), tokLine};
            }

            if (std::isalpha(static_cast<unsigned char>(ch)) || ch == '_' ||
                (ch == '.' && mPos + 1 < mSrc.size() &&
                 (std::isalpha(static_cast<unsigned char>(mSrc[mPos + 1])) || mSrc[mPos + 1] == '_'))) {
                const std::size_t start = mPos++;
                while (mPos < mSrc.size()) {
                    const unsigned char c = static_cast<unsigned char>(mSrc[mPos]);
                    if (std::isalnum(c) || c == '_' || c == '.') {
                        ++mPos;
                    } else {
                        break;
                    }
                }
                return {TokKind::Ident, std::string(mSrc.substr(start, mPos - start)), tokLine};
            }

            ++mPos;
            return {TokKind::Sym, std::string(1, ch), tokLine};
        }

    private:
        void skipWsAndComments() {
            while (mPos < mSrc.size()) {
                const char c = mSrc[mPos];
                if (c == ' ' || c == '\t' || c == '\r') {
                    ++mPos;
                } else if (c == '\n') {
                    ++mLine;
                    ++mPos;
                } else if (c == '/' && mPos + 1 < mSrc.size() && mSrc[mPos + 1] == '/') {
                    mPos += 2;
                    while (mPos < mSrc.size() && mSrc[mPos] != '\n') {
                        ++mPos;
                    }
                } else if (c == '/' && mPos + 1 < mSrc.size() && mSrc[mPos + 1] == '*') {
                    mPos += 2;
                    while (mPos + 1 < mSrc.size() && !(mSrc[mPos] == '*' && mSrc[mPos + 1] == '/')) {
                        if (mSrc[mPos] == '\n') {
                            ++mLine;
                        }
                        ++mPos;
                    }
                    if (mPos + 1 < mSrc.size()) {
                        mPos += 2;
                    } else {
                        mPos = mSrc.size();
                    }
                } else {
                    break;
                }
            }
        }

        std::string_view mSrc;
        std::size_t      mPos{};
        int              mLine{1};
    };

    ScalarKind parseScalar(const std::string_view s) noexcept {
        if (s == "int32")
            return ScalarKind::Int32;
        if (s == "int64")
            return ScalarKind::Int64;
        if (s == "uint32")
            return ScalarKind::Uint32;
        if (s == "uint64")
            return ScalarKind::Uint64;
        if (s == "sint32")
            return ScalarKind::Sint32;
        if (s == "sint64")
            return ScalarKind::Sint64;
        if (s == "bool")
            return ScalarKind::Bool;
        if (s == "fixed32")
            return ScalarKind::Fixed32;
        if (s == "sfixed32")
            return ScalarKind::Sfixed32;
        if (s == "float")
            return ScalarKind::Float;
        if (s == "fixed64")
            return ScalarKind::Fixed64;
        if (s == "sfixed64")
            return ScalarKind::Sfixed64;
        if (s == "double")
            return ScalarKind::Double;
        if (s == "string")
            return ScalarKind::String;
        if (s == "bytes")
            return ScalarKind::Bytes;
        return ScalarKind::None;
    }

    bool parseInt64Literal(std::string_view text, std::int64_t& out) noexcept {
        if (text.empty()) {
            return false;
        }
        bool neg = false;
        if (text.front() == '-') {
            neg = true;
            text.remove_prefix(1);
        }
        int base = 10;
        if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
            base = 16;
            text.remove_prefix(2);
        }
        std::uint64_t u      = 0;
        const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), u, base);
        if (ec != std::errc{} || ptr != text.data() + text.size()) {
            return false;
        }
        out = neg ? -static_cast<std::int64_t>(u) : static_cast<std::int64_t>(u);
        return true;
    }

    std::string joinScope(const std::string_view scope, const std::string_view name) {
        if (scope.empty()) {
            return std::string(name);
        }
        std::string res;
        res.reserve(scope.size() + 1 + name.size());
        res.append(scope);
        res.push_back('.');
        res.append(name);
        return res;
    }

    class Parser {
    public:
        Parser(const std::string_view                       src,
               std::unordered_map<std::string, MessageDef>& msgs,
               std::unordered_map<std::string, EnumDef>&    enums,
               std::size_t&                                 userMsgCount)
            : mLex(src), mMsgs(msgs), mEnums(enums), mUserMsgCount(userMsgCount) {
            advance();
        }

        bool parseFile(std::string* err) {
            std::string pkg;
            while (mCur.kind != TokKind::Eof) {
                if (isSym(";")) {
                    advance();
                } else if (isIdent("syntax") || isIdent("edition")) {
                    skipUntilSemi();
                } else if (isIdent("import")) {
                    skipUntilSemi();
                } else if (isIdent("option")) {
                    skipOptionStmt();
                } else if (isIdent("package")) {
                    advance();
                    if (mCur.kind == TokKind::Ident) {
                        pkg = mCur.text;
                        advance();
                    }
                    skipUntilSemi();
                } else if (isIdent("message")) {
                    if (!parseMessage(pkg, err)) {
                        return false;
                    }
                } else if (isIdent("enum")) {
                    if (!parseEnum(pkg, err)) {
                        return false;
                    }
                } else if (isIdent("service") || isIdent("extend")) {
                    skipBlockOrStmt();
                } else {

                    skipBlockOrStmt();
                }
            }
            return true;
        }

    private:
        void advance() {
            mCur = mLex.next();
        }

        [[nodiscard]] bool isSym(const std::string_view s) const noexcept {
            return mCur.kind == TokKind::Sym && mCur.text == s;
        }
        [[nodiscard]] bool isIdent(const std::string_view s) const noexcept {
            return mCur.kind == TokKind::Ident && mCur.text == s;
        }

        void skipUntilSemi() {
            while (mCur.kind != TokKind::Eof && !isSym(";")) {
                if (isSym("{")) {
                    skipBalanced('{', '}');
                } else {
                    advance();
                }
            }
            if (isSym(";")) {
                advance();
            }
        }

        void skipBalanced(const char openCh, const char closeCh) {
            const std::string openS(1, openCh);
            const std::string closeS(1, closeCh);
            if (!isSym(openS)) {
                return;
            }
            int depth = 1;
            advance();
            while (mCur.kind != TokKind::Eof && depth > 0) {
                if (isSym(openS)) {
                    ++depth;
                } else if (isSym(closeS)) {
                    --depth;
                }
                advance();
            }
        }

        void skipOptionStmt() {
            skipUntilSemi();
        }

        void skipFieldOptions() {
            if (isSym("[")) {
                skipBalanced('[', ']');
            }
        }

        void skipBlockOrStmt() {
            while (mCur.kind != TokKind::Eof && !isSym(";") && !isSym("{") && !isSym("}")) {
                advance();
            }
            if (isSym("{")) {
                skipBalanced('{', '}');
            } else if (isSym(";")) {
                advance();
            } else if (isSym("}")) {
                advance();
            }
        }

        bool parseEnum(const std::string_view scope, std::string* err) {
            advance();
            if (mCur.kind != TokKind::Ident) {
                if (err)
                    *err = "enum 缺少名称";
                return false;
            }
            EnumDef def;
            def.shortName = mCur.text;
            def.fullName  = joinScope(scope, def.shortName);
            advance();

            if (!isSym("{")) {
                skipUntilSemi();
                return true;
            }
            advance();

            while (mCur.kind != TokKind::Eof && !isSym("}")) {
                if (isSym(";")) {
                    advance();
                } else if (isIdent("option") || isIdent("reserved")) {
                    skipUntilSemi();
                } else if (mCur.kind == TokKind::Ident) {
                    const std::string valName = mCur.text;
                    advance();
                    if (isSym("=")) {
                        advance();
                        std::int64_t num = 0;
                        if (mCur.kind == TokKind::Int && parseInt64Literal(mCur.text, num)) {
                            def.values.try_emplace(num, valName);
                            advance();
                        }
                    }
                    skipFieldOptions();
                    skipUntilSemi();
                } else {
                    advance();
                }
            }
            if (isSym("}")) {
                advance();
            }
            mEnums[def.fullName] = std::move(def);
            return true;
        }

        bool parseMessage(const std::string_view scope, std::string* err) {
            advance();
            if (mCur.kind != TokKind::Ident) {
                if (err)
                    *err = "message 缺少名称";
                return false;
            }
            MessageDef msg;
            msg.shortName = mCur.text;
            msg.fullName  = joinScope(scope, msg.shortName);
            advance();

            if (!isSym("{")) {
                skipUntilSemi();
                return true;
            }
            advance();

            if (!parseMessageBody(msg, err)) {
                return false;
            }
            if (isSym("}")) {
                advance();
            }
            const bool isNew    = !mMsgs.contains(msg.fullName);
            mMsgs[msg.fullName] = std::move(msg);
            if (isNew) {
                ++mUserMsgCount;
            }
            return true;
        }

        bool parseMessageBody(MessageDef& msg, std::string* err) {
            while (mCur.kind != TokKind::Eof && !isSym("}")) {
                if (isSym(";")) {
                    advance();
                } else if (isIdent("option") || isIdent("reserved") || isIdent("extensions")) {
                    skipUntilSemi();
                } else if (isIdent("message")) {
                    if (!parseMessage(msg.fullName, err)) {
                        return false;
                    }
                } else if (isIdent("enum")) {
                    if (!parseEnum(msg.fullName, err)) {
                        return false;
                    }
                } else if (isIdent("extend")) {
                    skipBlockOrStmt();
                } else if (isIdent("oneof")) {
                    advance();
                    if (mCur.kind == TokKind::Ident) {
                        advance();
                    }
                    if (isSym("{")) {
                        advance();
                        while (mCur.kind != TokKind::Eof && !isSym("}")) {
                            if (isSym(";")) {
                                advance();
                            } else if (isIdent("option")) {
                                skipUntilSemi();
                            } else {
                                parseField(msg, false);
                            }
                        }
                        if (isSym("}")) {
                            advance();
                        }
                    }
                } else if (isIdent("map")) {
                    parseMapField(msg);
                } else if (isIdent("optional") || isIdent("required") || isIdent("repeated")) {
                    const bool rep = isIdent("repeated");
                    advance();
                    if (isIdent("group")) {
                        skipBlockOrStmt();
                    } else {
                        parseField(msg, rep);
                    }
                } else if (mCur.kind == TokKind::Ident) {
                    parseField(msg, false);
                } else {
                    advance();
                }
            }
            return true;
        }

        void parseMapField(MessageDef& msg) {
            advance();
            if (!isSym("<")) {
                skipUntilSemi();
                return;
            }
            advance();
            std::string keyType;
            std::string valType;
            if (mCur.kind == TokKind::Ident) {
                keyType = mCur.text;
                advance();
            }
            if (isSym(",")) {
                advance();
            }
            if (mCur.kind == TokKind::Ident) {
                valType = mCur.text;
                advance();
            }
            if (isSym(">")) {
                advance();
            }
            std::string fieldName;
            if (mCur.kind == TokKind::Ident) {
                fieldName = mCur.text;
                advance();
            }
            std::int64_t fieldNum = 0;
            if (isSym("=")) {
                advance();
                if (mCur.kind == TokKind::Int) {
                    parseInt64Literal(mCur.text, fieldNum);
                    advance();
                }
            }
            skipFieldOptions();
            skipUntilSemi();

            if (fieldName.empty() || fieldNum <= 0) {
                return;
            }

            MessageDef entry;
            entry.shortName = "__MapEntry_" + fieldName;
            entry.fullName  = joinScope(msg.fullName, entry.shortName);

            FieldDef kf;
            kf.number       = 1;
            kf.name         = "key";
            kf.rawType      = keyType;
            kf.scalar       = parseScalar(keyType);
            entry.fields[1] = std::move(kf);

            FieldDef vf;
            vf.number       = 2;
            vf.name         = "value";
            vf.rawType      = valType;
            vf.scalar       = parseScalar(valType);
            entry.fields[2] = std::move(vf);

            const std::string entryFull = entry.fullName;
            mMsgs[entryFull]            = std::move(entry);

            FieldDef mf;
            mf.number             = static_cast<std::uint32_t>(fieldNum);
            mf.name               = fieldName;
            mf.rawType            = "." + entryFull;
            mf.resolvedType       = entryFull;
            mf.isMessage          = true;
            mf.repeated           = true;
            msg.fields[mf.number] = std::move(mf);
        }

        void parseField(MessageDef& msg, const bool repeated) {
            if (mCur.kind != TokKind::Ident) {
                skipUntilSemi();
                return;
            }
            const std::string typeText = mCur.text;
            advance();

            if (mCur.kind != TokKind::Ident) {
                skipUntilSemi();
                return;
            }
            const std::string fieldName = mCur.text;
            advance();

            std::int64_t fieldNum = 0;
            if (isSym("=")) {
                advance();
                if (mCur.kind == TokKind::Int) {
                    parseInt64Literal(mCur.text, fieldNum);
                    advance();
                }
            }
            skipFieldOptions();
            skipUntilSemi();

            if (fieldNum <= 0) {
                return;
            }
            FieldDef f;
            f.number             = static_cast<std::uint32_t>(fieldNum);
            f.name               = fieldName;
            f.rawType            = typeText;
            f.scalar             = parseScalar(typeText);
            f.repeated           = repeated;
            msg.fields[f.number] = std::move(f);
        }

        Lexer                                        mLex;
        Token                                        mCur;
        std::unordered_map<std::string, MessageDef>& mMsgs;
        std::unordered_map<std::string, EnumDef>&    mEnums;
        std::size_t&                                 mUserMsgCount;
    };

} // namespace

void SchemaSet::clear() {
    mMessages.clear();
    mEnums.clear();
    mShortToFullMsg.clear();
    mShortToFullEnum.clear();
    mUserMessageCount = 0;
}

bool SchemaSet::addProtoText(const std::string_view source, std::string* const err) {
    Parser parser(source, mMessages, mEnums, mUserMessageCount);
    return parser.parseFile(err);
}

const std::string*
SchemaSet::resolveTypeName(const std::string_view scope, std::string_view raw, bool& outIsEnum) const {
    outIsEnum = false;
    if (raw.empty()) {
        return nullptr;
    }
    if (raw.front() == '.') {
        raw.remove_prefix(1);
        const std::string key(raw);
        if (const auto it = mMessages.find(key); it != mMessages.end()) {
            return &it->first;
        }
        if (const auto it = mEnums.find(key); it != mEnums.end()) {
            outIsEnum = true;
            return &it->first;
        }
        return nullptr;
    }

    std::string curScope(scope);
    for (;;) {
        const std::string candidate = curScope.empty() ? std::string(raw) : (curScope + "." + std::string(raw));
        if (const auto it = mMessages.find(candidate); it != mMessages.end()) {
            return &it->first;
        }
        if (const auto it = mEnums.find(candidate); it != mEnums.end()) {
            outIsEnum = true;
            return &it->first;
        }
        if (curScope.empty()) {
            break;
        }
        const auto dot = curScope.rfind('.');
        if (dot == std::string::npos) {
            curScope.clear();
        } else {
            curScope.erase(dot);
        }
    }

    const std::string rawStr(raw);
    if (const auto it = mShortToFullMsg.find(rawStr); it != mShortToFullMsg.end()) {
        if (const auto mit = mMessages.find(it->second); mit != mMessages.end()) {
            return &mit->first;
        }
    }
    if (const auto it = mShortToFullEnum.find(rawStr); it != mShortToFullEnum.end()) {
        if (const auto eit = mEnums.find(it->second); eit != mEnums.end()) {
            outIsEnum = true;
            return &eit->first;
        }
    }
    return nullptr;
}

void SchemaSet::link() {
    mShortToFullMsg.clear();
    mShortToFullEnum.clear();

    for (const auto& [full, def]: mMessages) {
        if (!def.shortName.starts_with("__MapEntry_")) {
            mShortToFullMsg.try_emplace(def.shortName, full);
        }
    }
    for (const auto& [full, def]: mEnums) {
        mShortToFullEnum.try_emplace(def.shortName, full);
    }

    for (auto& [msgFull, msg]: mMessages) {
        for (auto& [num, field]: msg.fields) {
            if (field.scalar != ScalarKind::None || !field.resolvedType.empty()) {
                continue;
            }
            bool isEnum = false;
            if (const std::string* resolved = resolveTypeName(msgFull, field.rawType, isEnum)) {
                field.resolvedType = *resolved;
                field.isEnum       = isEnum;
                field.isMessage    = !isEnum;
            }
        }
    }
}

const MessageDef* SchemaSet::findMessage(std::string_view name) const {
    if (name.empty()) {
        return nullptr;
    }
    if (name.front() == '.') {
        name.remove_prefix(1);
    }
    const std::string key(name);
    if (const auto it = mMessages.find(key); it != mMessages.end()) {
        return &it->second;
    }
    if (const auto sit = mShortToFullMsg.find(key); sit != mShortToFullMsg.end()) {
        if (const auto it = mMessages.find(sit->second); it != mMessages.end()) {
            return &it->second;
        }
    }
    return nullptr;
}

const EnumDef* SchemaSet::findEnum(std::string_view name) const {
    if (name.empty()) {
        return nullptr;
    }
    if (name.front() == '.') {
        name.remove_prefix(1);
    }
    const std::string key(name);
    if (const auto it = mEnums.find(key); it != mEnums.end()) {
        return &it->second;
    }
    if (const auto sit = mShortToFullEnum.find(key); sit != mShortToFullEnum.end()) {
        if (const auto it = mEnums.find(sit->second); it != mEnums.end()) {
            return &it->second;
        }
    }
    return nullptr;
}

std::vector<std::string> SchemaSet::messageNames() const {
    std::vector<std::string> out;
    out.reserve(mUserMessageCount);
    for (const auto& [full, def]: mMessages) {
        if (!def.shortName.starts_with("__MapEntry_")) {
            out.push_back(full);
        }
    }
    std::ranges::sort(out);
    return out;
}

std::vector<std::string> SchemaSet::extractImports(const std::string_view source) {
    std::vector<std::string> imports;
    Lexer                    lex(source);
    for (;;) {
        const Token tok = lex.next();
        if (tok.kind == TokKind::Eof) {
            break;
        }
        if (tok.kind == TokKind::Ident && tok.text == "import") {
            Token next = lex.next();
            if (next.kind == TokKind::Ident && (next.text == "public" || next.text == "weak")) {
                next = lex.next();
            }
            if (next.kind == TokKind::Str && !next.text.empty()) {
                imports.push_back(next.text);
            }
        }
    }
    return imports;
}

} // namespace PacketHelper::UI::Proto
