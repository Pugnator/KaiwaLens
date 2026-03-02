#pragma once

#include <string>
#include <cstring>
#include <libxml/parser.h>
#include <libxml/xmlreader.h>

#define _s(X) reinterpret_cast<const char *>(X)
#define NODENAME _s(cur_node->name)

class xmlContent
{
public:
  xmlContent() = default;
  xmlContent(const char *value);
  xmlContent(xmlChar *value);
  xmlContent(const xmlNode *node, const std::string &compare);
  ~xmlContent() = default;

  xmlContent &operator=(char *value)
  {
    content = value;
    xmlFree(value);
    return *this;
  }

  const char *c_str() const
  {
    return content.c_str();
  }

  std::string str() const
  {
    return content;
  }

  operator std::string() const
  {
    return content;
  }

  explicit operator bool() const
  {
    return content.empty() ? false : true;
  }

  std::string content;
};