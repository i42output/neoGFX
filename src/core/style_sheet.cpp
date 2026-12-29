// style_sheet.cpp
/*
  neogfx C++ App/Game Engine
  Copyright (c) 2024 Leigh Johnston.  All Rights Reserved.
  
  This program is free software: you can redistribute it and / or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.
  
  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.
  
  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <neogfx/neogfx.hpp>

#include <string>
#include <boost/functional/hash.hpp>

#include <neolib/file/parser.hpp>
#include <neogfx/core/style_sheet.hpp>
#include <neogfx/gfx/color.hpp>

#include "style_sheet_rules.hpp"

namespace neogfx
{
    namespace
    {
        template <typename T>
        using value_map_t = std::unordered_map<std::pair<std::string_view, std::string_view>, T, boost::hash<std::pair<std::string_view, std::string_view>>>;

        template <typename T>
        value_map_t<T>& value_map()
        {
            thread_local value_map_t<T> tValueMap;
            return tValueMap;
        }

        template <typename T>
        typename value_map_t<T>::iterator value_map_find(typename value_map_t<T>::key_type aKey)
        {
            return value_map<T>().find(aKey);
        }

        template <typename T>
        typename value_map_t<T>::iterator value_map_find(std::string_view const& aSelector, std::string_view const& aProperty)
        {
            return value_map<T>().find(typename value_map_t<T>::key_type{ aSelector, aProperty });
        }

        template <typename T>
        T& value_map_entry(std::string_view const& aSelector, std::string_view const& aProperty)
        {
            return value_map<T>()[typename value_map_t<T>::key_type{aSelector, aProperty}];
        }
    }

    template <>
    color const* evaluate_style_sheet_value<color>(i_style_sheet_value const& aValue)
    {
        using value_type = color;

        for (auto const& v : aValue)
        {
            auto existing = value_map_find<value_type>(v.first().to_std_string_view(), v.second().to_std_string_view());
            if (existing != value_map<value_type>().end())
                return &existing->second;

            if (v.first() == "nss.color")
            {
                if (v.second().empty())
                    continue;
                if (v.second()[0] == '#')
                    return &(value_map_entry<value_type>(v.first().to_std_string_view(), v.second().to_std_string_view()) = v.second().to_std_string());
            }
        }

        return nullptr;
    }

    template <>
    std::vector<length> const* evaluate_style_sheet_value<std::vector<length>>(i_style_sheet_value const& aValue)
    {
        using value_type = std::vector<length>;

        value_type* result = nullptr;

        for (auto const& v : aValue)
        {
            auto existing = value_map_find<value_type>(v.first().to_std_string_view(), v.second().to_std_string_view());
            if (existing != value_map<value_type>().end())
                return &existing->second;

            if (v.first() == "nss.value")
            {
                if (v.second().empty())
                    continue;
                auto& lengths = value_map_entry<value_type>(v.first().to_std_string_view(), v.second().to_std_string_view());
                result = &lengths;
            }
            else if (v.first() == "nss.length" && result)
            {
                if (v.second().empty())
                    continue;
                result->push_back(length::from_string(v.second()));
            }
        }

        return result;
    }

    template <>
    std::tuple<std::optional<color>, std::optional<length>, std::optional<border_style>> const* evaluate_style_sheet_value<std::tuple<std::optional<color>, std::optional<length>, std::optional<border_style>>>(i_style_sheet_value const& aValue)
    {
        using value_type = std::tuple<std::optional<color>, std::optional<length>, std::optional<border_style>>;

        value_type* result = nullptr;

        for (auto const& v : aValue)
        {
            auto existing = value_map_find<value_type>(v.first().to_std_string_view(), v.second().to_std_string_view());
            if (existing != value_map<value_type>().end())
                return &existing->second;

            if (v.second().empty())
                continue;

            if (v.first() == "nss.value")
            {
                auto& args = value_map_entry<value_type>(v.first().to_std_string_view(), v.second().to_std_string_view());
                result = &args;
            }
            else if (v.first() == "nss.length" && result)
            {
                std::get<1>(*result) = length::from_string(v.second());
            }
            else if (v.first() == "nss.color" && result)
            {
                std::get<0>(*result) = v.second().to_std_string();
            }
            else if (v.first() == "nss.border_style" && result)
            {
                std::get<2>(*result) = neolib::string_to_enum<border_style>(v.second().to_std_string());
            }
        }

        return result;
    }

    template <>
    std::optional<border_style> const* evaluate_style_sheet_value<std::optional<border_style>>(i_style_sheet_value const& aValue)
    {
        using value_type = std::optional<border_style>;

        value_type* result = nullptr;

        for (auto const& v : aValue)
        {
            auto existing = value_map_find<value_type>(v.first().to_std_string_view(), v.second().to_std_string_view());
            if (existing != value_map<value_type>().end())
                return &existing->second;

            if (v.second().empty())
                continue;

            // todo: four cardinal borders

            if (v.first() == "nss.value")
            {
                auto& borderStyle = value_map_entry<value_type>(v.first().to_std_string_view(), v.second().to_std_string_view());
                result = &borderStyle;
                *result = neolib::string_to_enum<border_style>(v.second().to_std_string());
            }
        }

        return result;
    }

    template <>
    std::optional<std::array<std::array<length, 2u>, 4u>> const* evaluate_style_sheet_value<std::optional<std::array<std::array<length, 2u>, 4u>>>(i_style_sheet_value const& aValue)
    {    
        using value_type = std::optional<std::array<std::array<length, 2u>, 4u>>;

        value_type* result = nullptr;

        std::pair<std::vector<length>, std::vector<length>> partialResult;
        bool secondPair = false;

        for (auto const& v : aValue)
        {
            auto existing = value_map_find<value_type>(v.first().to_std_string_view(), v.second().to_std_string_view());
            if (existing != value_map<value_type>().end())
                return &existing->second;

            if (v.first() == "nss.value" || v.first() == "nss.paired_values")
            {
                if (v.second().empty())
                    continue;
                auto& lengths = value_map_entry<value_type>(v.first().to_std_string_view(), v.second().to_std_string_view());
                result = &lengths;
            }
            else if (v.first() == "nss.pair_separator" && result)
            {
                secondPair = true;
            }
            else if (v.first() == "nss.length" && result)
            {
                if (v.second().empty())
                    continue;
                if (!secondPair)
                    partialResult.first.push_back(length::from_string(v.second()));
                else
                    partialResult.second.push_back(length::from_string(v.second()));
            }
        }

        if (result)
        {
            std::array<std::array<std::size_t, 4u>, 4u> constexpr indices =
            { {
                { 0, 0, 0, 0 },
                { 0, 1, 0, 1 },
                { 0, 1, 2, 1 },
                { 0, 1, 2, 3 }
            } };
            if (!partialResult.first.empty())
            {
                if (!result->has_value())
                    result->emplace();
                result->value()[0][0] = partialResult.first[indices[partialResult.first.size() - 1][0]];
                result->value()[1][0] = partialResult.first[indices[partialResult.first.size() - 1][1]];
                result->value()[2][0] = partialResult.first[indices[partialResult.first.size() - 1][2]];
                result->value()[3][0] = partialResult.first[indices[partialResult.first.size() - 1][3]];
            }
            if (result->has_value() && !partialResult.second.empty())
            {
                result->value()[0][1] = partialResult.second[indices[partialResult.second.size() - 1][0]];
                result->value()[1][1] = partialResult.second[indices[partialResult.second.size() - 1][1]];
                result->value()[2][1] = partialResult.second[indices[partialResult.second.size() - 1][2]];
                result->value()[3][1] = partialResult.second[indices[partialResult.second.size() - 1][3]];
            }
            else if (result->has_value())
            {
                result->value()[0][1] = result->value()[0][0];
                result->value()[1][1] = result->value()[1][0];
                result->value()[2][1] = result->value()[2][0];
                result->value()[3][1] = result->value()[3][0];
            }
        }

        return result;
    }

    style_sheet::style_sheet()
    {
    }

    style_sheet::style_sheet(i_style_sheet const& aSheet) :
        iSheet{ std::make_shared<std::string>(aSheet.sheet().to_std_string_view()) }
    {
        parse();
    }

    style_sheet::style_sheet(std::string const& aSheet) : 
        iSheet{ std::make_shared<std::string>(aSheet) }
    {
        parse();
    }

    style_sheet::style_sheet(std::string_view const& aSheet) :
        iSheet{ std::make_shared<std::string>(aSheet) }
    {
        parse();
    }

    style_sheet::style_sheet(std::istream& aSheet)
    {
        std::ostringstream oss;
        oss << aSheet.rdbuf();
        iSheet = std::make_shared<std::string>(oss.str());
        parse();
    }

    style_sheet& style_sheet::operator=(i_style_sheet const& aSheet)
    {
        iSheet = std::make_shared<std::string>(aSheet.sheet().to_std_string_view());
        iSheetView = std::nullopt;
        parse();
        return *this;
    }

    style_sheet& style_sheet::operator=(std::string const& aSheet)
    {
        iSheet = std::make_shared<std::string>(aSheet);
        iSheetView = std::nullopt;
        parse();
        return *this;
    }

    style_sheet& style_sheet::operator=(std::string_view const& aSheet)
    {
        iSheet = std::make_shared<std::string>(aSheet);
        iSheetView = std::nullopt;
        parse();
        return *this;
    }

    style_sheet& style_sheet::operator=(std::istream& aSheet)
    {
        std::ostringstream oss;
        oss << aSheet.rdbuf();
        iSheet = std::make_shared<std::string>(oss.str());
        iSheetView = std::nullopt;
        parse();
        return *this;
    }

    i_string_view& style_sheet::sheet() const
    {
        if (!iSheetView.has_value())
            iSheetView.emplace(*iSheet);
        return iSheetView.value();
    }

    bool style_sheet::has_value(i_string_view const& aSelector, i_string_view const& aProperty) const
    {
        auto const& result = value(aSelector, aProperty);
        return !result.empty();
    }

    style_sheet_value const& style_sheet::value(i_string_view const& aSelector, i_string_view const& aProperty) const
    {
        static style_sheet_value const tNoResult;

        thread_local std::vector<std::pair<i_string_view::const_iterator, i_string_view::const_iterator>> tBits;
        tBits.clear();
        neolib::tokens(aSelector[0] == '.' ? std::next(aSelector.begin()) : aSelector.begin(), aSelector.end(), ":"s, tBits);
        for (auto const& bit : tBits)
        {
            auto selector = iSelectors.find("." + std::string{ bit.first, bit.second });
            if (selector != iSelectors.end())
            {
                auto property = selector->second.find(aProperty);
                if (property != selector->second.end())
                    return property->second;
            }
        }

        return tNoResult;
    }

    std::string style_sheet::to_string() const
    {
        return sheet().to_std_string();
    }

    namespace nss
    {
        enum class symbol
        {
            Sheet,
            Eof,
            Whitespace,
            Comment,
            Rule,
            Media,
            MediaQueries,
            AtRule,
            RuleSet,
            Statement,
            Other,
            Text,
            Block,
            Selector,
            SelectorText,
            Declarations,
            Declaration,
            Ignored,
            Property,
            Value,
            ValuePart,
            Important,
            PairSeparator,
            Identifier,
            Number,
            Digits,
            Color,
            HexDigit,
            Length,
            Unit,
            BorderStyle,
            Function,
            Brackets,
            String
        };
    }
}

declare_symbols(neogfx::nss::symbol)
declare_symbol(neogfx::nss::symbol, Sheet)
declare_symbol(neogfx::nss::symbol, Eof)
declare_symbol(neogfx::nss::symbol, Whitespace)
declare_symbol(neogfx::nss::symbol, Comment)
declare_symbol(neogfx::nss::symbol, Rule)
declare_symbol(neogfx::nss::symbol, Media)
declare_symbol(neogfx::nss::symbol, MediaQueries)
declare_symbol(neogfx::nss::symbol, AtRule)
declare_symbol(neogfx::nss::symbol, RuleSet)
declare_symbol(neogfx::nss::symbol, Statement)
declare_symbol(neogfx::nss::symbol, Other)
declare_symbol(neogfx::nss::symbol, Text)
declare_symbol(neogfx::nss::symbol, Block)
declare_symbol(neogfx::nss::symbol, Selector)
declare_symbol(neogfx::nss::symbol, SelectorText)
declare_symbol(neogfx::nss::symbol, Declarations)
declare_symbol(neogfx::nss::symbol, Declaration)
declare_symbol(neogfx::nss::symbol, Ignored)
declare_symbol(neogfx::nss::symbol, Property)
declare_symbol(neogfx::nss::symbol, Value)
declare_symbol(neogfx::nss::symbol, ValuePart)
declare_symbol(neogfx::nss::symbol, Important)
declare_symbol(neogfx::nss::symbol, PairSeparator)
declare_symbol(neogfx::nss::symbol, Identifier)
declare_symbol(neogfx::nss::symbol, Number)
declare_symbol(neogfx::nss::symbol, Digits)
declare_symbol(neogfx::nss::symbol, Color)
declare_symbol(neogfx::nss::symbol, HexDigit)
declare_symbol(neogfx::nss::symbol, Length)
declare_symbol(neogfx::nss::symbol, Unit)
declare_symbol(neogfx::nss::symbol, BorderStyle)
declare_symbol(neogfx::nss::symbol, Function)
declare_symbol(neogfx::nss::symbol, Brackets)
declare_symbol(neogfx::nss::symbol, String)
end_declare_symbols(neogfx::nss::symbol)

namespace neogfx
{
    namespace nss
    {
        enable_neolib_parser(symbol)

        // any character but these
        inline neolib::parser_range<symbol> any_except(std::string_view aCharacters)
        {
            auto result = range('\0', '\0');
            result.negate = true;
            for (auto const ch : aCharacters)
                result.exclusions.insert(static_cast<unsigned char>(ch));
            return result;
        }

        // everything from one to the other
        inline neolib::parser_concatenation<symbol> enclosed(std::string_view aOpen, std::string const& aClose)
        {
            auto result = sequence(neolib::parser_terminal<symbol>{ aOpen.data(), aOpen.size() });
            result.closer.emplace_back(aClose);
            return result;
        }

        // what isn't understood is passed over (a declaration, otherwise a rule), as CSS has it, rather than failing the rest of the sheet
        neolib::parser_rule<symbol> const sRules[] =
        {
            ( symbol::Sheet >> sequence(symbol::Whitespace , repeat(symbol::Rule / sequence('}'_ , symbol::Whitespace)) , symbol::Eof) ),
            ( symbol::Eof >> ""_ ),
            ( symbol::Whitespace >> repeat(' '_ | '\r' | '\n' | '\t' | '\f' | symbol::Comment) ),
            ( symbol::Comment >> enclosed("/*", "*/") ),
            ( symbol::Rule >> sequence((symbol::Media <=> "nss.media_rule"_concept) / symbol::AtRule / (symbol::RuleSet <=> "nss.rule"_concept) / symbol::Statement / symbol::Other , symbol::Whitespace) ),
            ( symbol::Media >> sequence("@media"_ , (symbol::MediaQueries <=> "nss.media"_concept) , '{'_ , symbol::Whitespace , repeat(symbol::Rule) , '}'_) ),
            ( symbol::MediaQueries >> +repeat(any_except("{};")) ),
            ( symbol::AtRule >> sequence('@'_ , symbol::Text , ';'_ / symbol::Block) ),
            ( symbol::RuleSet >> sequence((symbol::Selector <=> "nss.selector"_concept) , repeat(sequence(','_ , symbol::Whitespace , (symbol::Selector <=> "nss.selector"_concept))) ,
                '{'_ , symbol::Whitespace , symbol::Declarations , '}'_) ),
            ( symbol::Statement >> sequence(symbol::Text , symbol::Block) ),
            ( symbol::Other >> any_except("}") ),
            ( symbol::Text >> repeat(symbol::String / symbol::Brackets / symbol::Comment / any_except("{};")) ),
            ( symbol::Block >> sequence('{'_ , repeat(symbol::String / symbol::Comment / symbol::Block / any_except("{}")) , '}'_) ),
            ( symbol::Selector >> +repeat(symbol::String / symbol::Brackets / symbol::Comment / symbol::SelectorText) ),
            ( symbol::SelectorText >> +repeat(any_except("{};,@/\"'([")) ),

            ( symbol::Declarations >> repeat(sequence((symbol::Declaration <=> "nss.declaration"_concept) / symbol::Ignored , symbol::Whitespace)) ),
            ( symbol::Declaration >> sequence((symbol::Property <=> "nss.property"_concept) , symbol::Whitespace , ':'_ , symbol::Whitespace , (symbol::Value <=> "nss.value"_concept) , symbol::Whitespace ,
                optional(symbol::Important <=> "nss.important"_concept) , symbol::Whitespace , repeat(';'_)) ),
            ( symbol::Ignored >> sequence(+repeat(symbol::String / symbol::Brackets / symbol::Comment / symbol::Block / any_except("{};")) , repeat(';'_)) ),
            ( symbol::Ignored >> ';'_ ),
            ( symbol::Property >> symbol::Identifier ),
            ( symbol::Value >> sequence(symbol::ValuePart , repeat(sequence(symbol::Whitespace , symbol::ValuePart))) ),
            ( symbol::ValuePart >> (symbol::Color <=> "nss.color"_concept) / (symbol::Length <=> "nss.length"_concept) / (symbol::Number <=> "nss.integer"_concept) /
                (symbol::Function <=> "nss.function"_concept) / (symbol::BorderStyle <=> "nss.border_style"_concept) / symbol::Identifier / symbol::String / symbol::Brackets /
                (symbol::PairSeparator <=> "nss.pair_separator"_concept) / any_except("{};!/ \r\n\t\f") ),
            ( symbol::PairSeparator >> '/'_ ),
            ( symbol::Important >> sequence('!'_ , symbol::Whitespace , "important"_) ),

            ( symbol::Identifier >> +repeat(range('A', 'Z') | range('a', 'z') | range('0' , '9') | '-' | '_') ),
            ( symbol::String >> enclosed("\"", "\"") ),
            ( symbol::String >> enclosed("'", "'") ),
            ( symbol::Function >> sequence(symbol::Identifier , symbol::Brackets) ),
            ( symbol::Brackets >> sequence('('_ , repeat(symbol::String / symbol::Brackets / any_except("(){}")) , ')'_) ),
            ( symbol::Brackets >> sequence('['_ , repeat(symbol::String / any_except("[]{}")) , ']'_) ),
            ( symbol::Color >> sequence('#'_ , +repeat(symbol::HexDigit)) ),
            ( symbol::HexDigit >> (range('0', '9') | range('A', 'F') | range('a', 'f')) ),
            ( symbol::Length >> sequence(symbol::Number, symbol::Unit) ),
            ( symbol::Unit >> ("cm"_ / "mm"_ / "in"_ / "px"_ / "pt"_ / "pc"_ / "em"_ / "ex"_ / "ch"_ / "rem"_ / "vw"_ / "vh"_ / "vmin"_ / "vmax"_ / "%"_ ) ),
            ( symbol::Number >> sequence(optional('+'_ | '-') , symbol::Digits , optional(sequence('.'_ , symbol::Digits))) ),
            ( symbol::Number >> sequence(optional('+'_ | '-') , '.'_ , symbol::Digits) ),
            ( symbol::Digits >> +repeat(range('0', '9')) ),
            ( symbol::BorderStyle >> ("dotted"_ / "dashed"_ / "solid"_ / "double"_ / "groove"_ / "ridge"_ / "inset"_ / "outset"_ / "none"_ / "hidden"_ ) )
        };

        namespace
        {
            using ast_node = neolib::parser<symbol>::ast_node;

            bool is(ast_node const& aNode, std::string_view aConcept)
            {
                return aNode.c.has_value() && aNode.c.value() == aConcept;
            }

            // without its comments, nor the space around it
            std::string text_of(std::string_view aText)
            {
                std::string result{ aText };
                for (std::size_t comment; (comment = result.find("/*")) != std::string::npos;)
                {
                    auto const end = result.find("*/", comment + 2u);
                    result.replace(comment, end == std::string::npos ? std::string::npos : end + 2u - comment, " ");
                }
                auto const space = " \r\n\t\f";
                result.erase(0u, std::min(result.find_first_not_of(space), result.size()));
                result.erase(result.find_last_not_of(space) + 1u);
                return result;
            }

            // aVisit is given each rule's node and the queries of the @media rules that it's in
            template <typename Visitor>
            void visit_rules(ast_node const& aNode, std::vector<std::string>& aMedia, Visitor const& aVisit)
            {
                if (is(aNode, "nss.rule"))
                    return aVisit(aNode, aMedia);
                auto const outer = aMedia.size();
                for (auto const& child : aNode.children)
                    if (is(*child, "nss.media"))
                        aMedia.push_back(text_of(child->value));
                    else
                        visit_rules(*child, aMedia, aVisit);
                aMedia.resize(outer);
            }

            template <typename Visitor>
            void parse_sheet(std::string_view aSheet, Visitor const& aVisit)
            {
                neolib::parser<symbol> parser{ sRules };
                if (!parser.parse(symbol::Sheet, aSheet))
                    return;
                parser.create_ast();
                std::vector<std::string> media;
                visit_rules(parser.ast(), media, aVisit);
            }
        }

        std::vector<rule> parse_rules(std::string_view aSheet)
        {
            std::vector<rule> result;
            parse_sheet(aSheet, [&](ast_node const& aRule, std::vector<std::string> const& aMedia)
            {
                rule next{ aMedia };
                for (auto const& part : aRule.children)
                {
                    if (is(*part, "nss.selector"))
                        next.selectors.push_back(text_of(part->value));
                    else if (is(*part, "nss.declaration"))
                    {
                        declaration d;
                        for (auto const& detail : part->children)
                            if (is(*detail, "nss.property"))
                                d.property = text_of(detail->value);
                            else if (is(*detail, "nss.value"))
                                d.value = text_of(detail->value);
                            else if (is(*detail, "nss.important"))
                                d.important = true;
                        next.declarations.push_back(std::move(d));
                    }
                }
                result.push_back(std::move(next));
            });
            return result;
        }
    }

    namespace
    {
        void create_values(style_sheet_value& aValue, nss::ast_node const& aNode)
        {
            if (aNode.c.has_value())
                aValue.emplace_back(string{ aNode.c.value() }, string{ nss::text_of(aNode.value) });
            for (auto const& child : aNode.children)
                create_values(aValue, *child);
        }
    }

    void style_sheet::parse()
    {
        iSelectors.clear();
        nss::parse_sheet(sheet().to_std_string_view(), [&](nss::ast_node const& aRule, std::vector<std::string> const& aMedia)
        {
            if (!aMedia.empty())
                return;
            property_map properties;
            for (auto const& part : aRule.children)
                if (nss::is(*part, "nss.declaration"))
                {
                    std::string property;
                    for (auto const& detail : part->children)
                        if (nss::is(*detail, "nss.property"))
                            property = nss::text_of(detail->value);
                        else if (nss::is(*detail, "nss.value"))
                        {
                            style_sheet_value value;
                            create_values(value, *detail);
                            properties[string{ property }] = value;
                        }
                }
            for (auto const& part : aRule.children)
                if (nss::is(*part, "nss.selector"))
                    for (auto const& p : properties)
                        iSelectors[string{ nss::text_of(part->value) }][p.first] = p.second;
        });
    }
}
