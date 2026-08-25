/**
 * @file stroke_groups.cc
 * @brief KanjiVG SVG nesting → stroke/group rows (see the header).
 */

#include "dicts/kanji_vg_stroke_groups.hpp"

#include <libxml/parser.h>
#include <libxml/tree.h>

#include <optional>
#include <string_view>

namespace DictManagement
{
namespace
{

/// "kvg:05b66" → 0, "kvg:05b66-g4" → 4, anything else → nothing.
/// The StrokePaths/StrokeNumbers wrappers carry an underscore id and are
/// transparent; a group without a kvg id contributes no number either.
std::optional<int> groupNumberOf(std::string_view id)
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
    int num = 0;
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

} // namespace

std::vector<KanjiVgStrokeGroup> strokeGroupsFromKanjiVgSvg(const std::string &svgXml)
{
    std::vector<KanjiVgStrokeGroup> rows;
    xmlDocPtr doc = xmlReadMemory(svgXml.data(), static_cast<int>(svgXml.size()), "kanjivg.svg", nullptr,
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

} // namespace DictManagement
