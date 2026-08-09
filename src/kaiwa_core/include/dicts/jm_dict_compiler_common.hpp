#pragma once

#include <array>
#include <string>
#include <string_view>
#include <vector>

#include <libxml/xmlreader.h>

namespace Jmdict
{
enum class ReaderState
{
    None,
    Entry,
    Kanji,
    Reading,
    Sense,
    Gloss,
};

inline bool isStart(const xmlTextReaderPtr reader, std::string_view name)
{
    return xmlTextReaderNodeType(reader) == XML_READER_TYPE_ELEMENT &&
           name == reinterpret_cast<const char *>(xmlTextReaderConstName(reader));
}

inline bool isEnd(const xmlTextReaderPtr reader, std::string_view name)
{
    return xmlTextReaderNodeType(reader) == XML_READER_TYPE_END_ELEMENT &&
           name == reinterpret_cast<const char *>(xmlTextReaderConstName(reader));
}

inline std::string_view getLocalName(const xmlTextReaderPtr reader)
{
    const xmlChar *name = xmlTextReaderConstName(reader);
    if (!name)
    {
        return {};
    }
    return reinterpret_cast<const char *>(name);
}

inline std::string getNodeValue(const xmlTextReaderPtr reader)
{
    const xmlChar *value = xmlTextReaderConstValue(reader);
    if (!value)
    {
        return std::string();
    }
    return reinterpret_cast<const char *>(value);
}

inline std::string getAttribute(const xmlTextReaderPtr reader, const char *attribute)
{
    xmlChar *value = xmlTextReaderGetAttribute(reader, reinterpret_cast<const xmlChar *>(attribute));
    if (!value)
    {
        return std::string();
    }
    std::string result = reinterpret_cast<const char *>(value);
    xmlFree((void *)value);
    return result;
}
} // namespace Jmdict
