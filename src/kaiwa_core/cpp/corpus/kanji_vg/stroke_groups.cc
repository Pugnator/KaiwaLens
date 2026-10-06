/**
 * @file stroke_groups.cc
 * @brief KanjiVG SVG nesting → stroke/group rows (see the header).
 */

#include "dicts/kanji_vg_stroke_groups.hh"

#include <cstdint>
#include <libxml/parser.h>
#include <libxml/tree.h>

#include <algorithm>
#include <optional>
#include <string_view>
#include <utility>

namespace DictManagement
{
namespace
{

/// "kvg:05b66" → 0, "kvg:05b66-g4" → 4, anything else → nothing.
/// The StrokePaths/StrokeNumbers wrappers carry an underscore id and are
/// transparent; a group without a kvg id contributes no number either.
std::optional<int32_t> groupNumberOf(std::string_view id)
{
    if (!id.starts_with("kvg:") || id.find('_') != std::string_view::npos)
    {
        return std::nullopt;
    }
    const auto g = id.rfind("-g");
    if (g == std::string_view::npos)
    {
        return 0; // the kanji's own group
    }
    int32_t num = 0;
    for (const char c : id.substr(g + 2))
    {
        if (c < '0' || c > '9')
        {
            return std::nullopt;
        }
        num = num * 10 + (c - '0');
    }
    return num;
}

std::string attribute(xmlNodePtr node, const char *name)
{
    xmlChar *value = xmlGetProp(node, reinterpret_cast<const xmlChar *>(name));
    if (value == nullptr)
    {
        return {};
    }
    std::string out(reinterpret_cast<const char *>(value));
    xmlFree(value);
    return out;
}

void walk(xmlNodePtr node, std::string &chain, std::vector<KanjiVgStrokeGroup> &rows)
{
    for (xmlNodePtr cur = node; cur != nullptr; cur = cur->next)
    {
        if (cur->type != XML_ELEMENT_NODE)
        {
            continue;
        }
        const std::string_view name(reinterpret_cast<const char *>(cur->name));
        if (name == "path")
        {
            const std::string id = attribute(cur, "id");
            // Only strokes with a kvg stroke id count ("kvg:05b66-s6");
            // and only ones inside at least the kanji's own group.
            if (id.starts_with("kvg:") && id.find("-s") != std::string::npos && !chain.empty())
            {
                rows.push_back({id.substr(4), chain + ","});
            }
            continue;
        }
        if (name == "g")
        {
            if (const auto num = groupNumberOf(attribute(cur, "id")); num.has_value())
            {
                const std::size_t mark = chain.size();
                chain += "," + std::to_string(*num);
                walk(cur->children, chain, rows);
                chain.resize(mark);
            }
            else
            {
                walk(cur->children, chain, rows); // transparent wrapper
            }
            continue;
        }
        walk(cur->children, chain, rows);
    }
}

/// The stroke number in "kvg:05b66-s6": 6. Zero when there is none.
int32_t strokeNumberOf(std::string_view id)
{
    const auto s = id.rfind("-s");
    if (s == std::string_view::npos)
    {
        return 0;
    }
    int32_t num = 0;
    for (const char c : id.substr(s + 2))
    {
        if (c < '0' || c > '9')
        {
            return 0;
        }
        num = num * 10 + (c - '0');
    }
    return num;
}

void collectPaths(xmlNodePtr node, std::vector<std::pair<int32_t, KanjiVgStrokePath>> &out)
{
    for (xmlNodePtr cur = node; cur != nullptr; cur = cur->next)
    {
        if (cur->type != XML_ELEMENT_NODE)
        {
            continue;
        }
        if (std::string_view(reinterpret_cast<const char *>(cur->name)) == "path")
        {
            const std::string id = attribute(cur, "id");
            const int32_t number = id.starts_with("kvg:") ? strokeNumberOf(id) : 0;
            if (number > 0)
            {
                // kvg:type: libxml's xmlGetProp matches the local name,
                // whether or not the kvg prefix was declared.
                std::string type = attribute(cur, "type");
                if (type.empty())
                {
                    type = attribute(cur, "kvg:type");
                }
                out.push_back({number, {attribute(cur, "d"), type}});
            }
            continue;
        }
        collectPaths(cur->children, out);
    }
}

} // namespace

std::vector<KanjiVgStrokeGroup> strokeGroupsFromKanjiVgSvg(const std::string &svgXml)
{
    std::vector<KanjiVgStrokeGroup> rows;
    xmlDocPtr doc = xmlReadMemory(svgXml.data(), static_cast<int32_t>(svgXml.size()), "kanjivg.svg", nullptr,
                                  XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING);
    if (doc == nullptr)
    {
        return rows;
    }
    std::string chain;
    walk(xmlDocGetRootElement(doc), chain, rows);
    xmlFreeDoc(doc);
    return rows;
}

std::vector<KanjiVgStrokePath> strokePathsFromKanjiVgSvg(const std::string &svgXml)
{
    std::vector<KanjiVgStrokePath> paths;
    xmlDocPtr doc = xmlReadMemory(svgXml.data(), static_cast<int32_t>(svgXml.size()), "kanjivg.svg", nullptr,
                                  XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING);
    if (doc == nullptr)
    {
        return paths;
    }
    std::vector<std::pair<int32_t, KanjiVgStrokePath>> numbered;
    collectPaths(xmlDocGetRootElement(doc), numbered);
    xmlFreeDoc(doc);
    // Stroke ORDER is the payload: by the number in the id, not by where
    // the path happens to sit in the document.
    std::stable_sort(numbered.begin(), numbered.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    for (auto &[number, path] : numbered)
    {
        paths.push_back(std::move(path));
    }
    return paths;
}

} // namespace DictManagement
