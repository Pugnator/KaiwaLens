#include "xmlcontent.hpp"
#include "metrics/profiler.hpp"

xmlContent::xmlContent(xmlChar *value)
{
  RECORD_CALL();
  if (value != nullptr)
  {
    content = reinterpret_cast<const char *>(value);
    xmlFree(value);
  }
}

xmlContent::xmlContent(const char *value)
    : content(value != nullptr ? value : "")
{
}

xmlContent::xmlContent(const xmlNode *node, const std::string &compare)
{
  RECORD_CALL();
  if (node != nullptr && !strcmp(reinterpret_cast<const char *>(node->name), compare.c_str()))
  {
    xmlChar *tmp = xmlNodeGetContent(node);
    if (tmp != nullptr)
    {
      content = reinterpret_cast<const char *>(tmp);
      xmlFree(tmp);
    }
  }
}
