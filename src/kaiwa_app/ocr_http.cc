#include <curl/curl.h>
#include <iostream>
#include "kaiwa_app.hpp"

using json = nlohmann::json;

size_t write_callback(void *contents, size_t size, size_t nmemb, std::string *response)
{
  size_t total_size = size * nmemb;
  response->append((char *)contents, total_size);
  return total_size;
}

json http_post_image(const std::string &url, const std::vector<BYTE> &imageData)
{
  CURL *curl = curl_easy_init();
  if (!curl)
  {
    std::cerr << "Failed to initialize CURL\n";
    return json();
  }

  struct curl_slist *headers = nullptr;
  headers = curl_slist_append(headers, "Content-Type: application/octet-stream");

  std::string response;
  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_POST, 1L);
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
  curl_easy_setopt(curl, CURLOPT_POSTFIELDS, imageData.data());
  curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, imageData.size());

  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);
  curl_easy_setopt(curl, CURLOPT_VERBOSE, 1L);

  CURLcode res = curl_easy_perform(curl);
  if (res != CURLE_OK)
  {
    std::cerr << "CURL error: " << curl_easy_strerror(res) << "\n";
  }

  curl_slist_free_all(headers);
  curl_easy_cleanup(curl);
  json result;
  try
  {
    result = json::parse(response);
  }
  catch (json::parse_error &e)
  {
    std::cerr << "JSON parsing error: " << e.what() << "\n";
  }
  return result;
}

json http_get_json(const std::string &url)
{
  CURL *curl = curl_easy_init();
  if (!curl)
  {
    std::cerr << "Failed to initialize CURL\n";
    return json();
  }

  std::string response;
  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

  CURLcode res = curl_easy_perform(curl);
  json result;
  if (res != CURLE_OK)
  {
    std::cerr << "CURL error: " << curl_easy_strerror(res) << "\n";
  }
  else
  {
    try
    {
      result = json::parse(response);
    }
    catch (json::parse_error &e)
    {
      std::cerr << "JSON parsing error: " << e.what() << "\n";
    }
  }

  curl_easy_cleanup(curl);
  return result;
}