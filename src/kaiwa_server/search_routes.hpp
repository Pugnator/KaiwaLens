#include "crow.h"
#include "crow/logging.h"
#include "crow/middlewares/session.h"
#include <nlohmann/json.hpp>
#include "logger/log.hpp"
#include <curl/curl.h>
#include "kaiwalens.hpp"

namespace
{
  std::string urlDecode(const std::string &encoded)
  {
    int output_length;
    const auto decoded_value = curl_easy_unescape(nullptr, encoded.c_str(), static_cast<int>(encoded.length()), &output_length);
    std::string result(decoded_value, output_length);
    curl_free(decoded_value);
    return result;
  }
}
namespace SearchRoutes
{
  using Session = crow::SessionMiddleware<crow::InMemoryStore>;
  void initRoutes(crow::App<crow::CookieParser, Session> &app)
  {
    auto search = std::make_shared<Search::DictSearch>();

    ////////////////////////////////////// JMDICT ////////////////////////////////////////////////
    CROW_ROUTE(app, "/jmdict/gloss/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                  {
    CROW_LOG_INFO << id;   
    auto result = search->jmdict->gloss_by_id(id);  
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jmdict/reading/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                    {
    auto result = search->jmdict->reading_by_id(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jmdict/relevantInfo/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                         {
    auto result = search->jmdict->relevantInfo_by_id(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jmdict/sense_info/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                       {
    auto result = search->jmdict->sense_info_by_id(id); 
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jmdict/kanji/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                  {
    auto result = search->jmdict->kanji_by_id(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jmdict/pos/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                {
    auto result = search->jmdict->pos_by_id(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jmdict/cross_refs/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                       {
    auto result = search->jmdict->cross_refs_by_id(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jmdict/all_possible_relevantInfo_values").methods("GET"_method)([search](const crow::request &req, crow::response &res)
                                                                                      {
    auto result = search->jmdict->all_possible_relevantInfo_values();
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jmdict/all_possible_dialect_values").methods("GET"_method)([search](const crow::request &req, crow::response &res)
                                                                                 {
    auto result = search->jmdict->all_possible_dialect_values();
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jmdict/all_possible_fieldOfApplication_values").methods("GET"_method)([search](const crow::request &req, crow::response &res)
                                                                                            {
    auto result = search->jmdict->all_possible_fieldOfApplication_values();
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jmdict/all_possible_pos_values").methods("GET"_method)([search](const crow::request &req, crow::response &res)
                                                                             {
    auto result = search->jmdict->all_possible_pos_values();
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jmdict/id_by_kanji/<string>").methods("GET"_method)([search](const crow::request &req, crow::response &res, std::string word)
                                                                          {
    auto result = search->jmdict->id_by_kanji(urlDecode(word));
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jmdict/id_by_reading/<string>").methods("GET"_method)([search](const crow::request &req, crow::response &res, std::string reading)
                                                                            {
    auto result = search->jmdict->id_by_reading(urlDecode(reading));
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jmdict/id_by_glossary/<string>").methods("GET"_method)([search](const crow::request &req, crow::response &res, std::string glossary)
                                                                             {
    auto result = search->jmdict->id_by_glossary(urlDecode(glossary));
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jmdict/id_by_fieldOfApplication/<string>").methods("GET"_method)([search](const crow::request &req, crow::response &res, std::string field)
                                                                                       {
    auto result = search->jmdict->id_by_fieldOfApplication(urlDecode(field));
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jmdict/id_by_pos/<string>").methods("GET"_method)([search](const crow::request &req, crow::response &res, std::string pos)
                                                                        {
    auto result = search->jmdict->id_by_pos(urlDecode(pos));
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jmdict/id_by_relevantInfo/<string>").methods("GET"_method)([search](const crow::request &req, crow::response &res, std::string field)
                                                                                 {
    auto result = search->jmdict->id_by_relevantInfo(urlDecode(field));
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jmdict/id_by_dialect/<string>").methods("GET"_method)([search](const crow::request &req, crow::response &res, std::string field)
                                                                            {
    auto result = search->jmdict->id_by_dialect(urlDecode(field));
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    ////////////////////////////////////// KANJIDICT ////////////////////////////////////////////////

    CROW_ROUTE(app, "/kanjidict/all_ids").methods("GET"_method)([search](const crow::request &req, crow::response &res)
                                                                {
    auto result = search->kanjidict->all_ids();
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/kanjidict/ids_by_grade/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t grade)
                                                                            {
    auto result = search->kanjidict->ids_by_grade(grade);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/kanjidict/ids_by_freq/<uint>/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t freq, uint32_t range)
                                                                                  {  
    auto result = search->kanjidict->ids_by_freq(freq, range);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/kanjidict/ids_in_string/<string>").methods("GET"_method)([search](const crow::request &req, crow::response &res, std::string str)
                                                                               {
    auto result = search->kanjidict->ids_in_string(urlDecode(str));
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/kanjidict/ids_by_jlpt/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t jlpt)
                                                                           {
    auto result = search->kanjidict->ids_by_jlpt(jlpt);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/kanjidict/ids_by_stroke_number/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t strokes)
                                                                                    {
    auto result = search->kanjidict->ids_by_stroke_number(strokes);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/kanjidict/id_by_literal/<string>").methods("GET"_method)([search](const crow::request &req, crow::response &res, std::string literal)
                                                                               {
    auto result = search->kanjidict->id_by_literal(urlDecode(literal));
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/kanjidict/id_by_code_point/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t ucs)
                                                                                {
    auto result = search->kanjidict->id_by_code_point(ucs);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/kanjidict/code_point_by_id/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                                {
    auto result = search->kanjidict->code_point_by_id(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/kanjidict/stroke_number_by_id/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                                   {

    auto result = search->kanjidict->stroke_number_by_id(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/kanjidict/jlpt_by_id/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                          {
    auto result = search->kanjidict->jlpt_by_id(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/kanjidict/grade_by_id/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                           {
    auto result = search->kanjidict->grade_by_id(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/kanjidict/freq_by_id/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                          {
    auto result = search->kanjidict->freq_by_id(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/kanjidict/literal_by_id/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                             {

    auto result = search->kanjidict->literal_by_id(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/kanjidict/kun_by_id/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                         {
    auto result = search->kanjidict->kun_by_id(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/kanjidict/on_by_id/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                        {
    auto result = search->kanjidict->on_by_id(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/kanjidict/meaning_by_id/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                             {
    auto result = search->kanjidict->meaning_by_id(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/kanjidict/nanori_by_id/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                            {
    auto result = search->kanjidict->nanori_by_id(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    ////////////////////////////////////// JLPT ////////////////////////////////////////////////

    CROW_ROUTE(app, "/jlpt/words/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t level)
                                                                {
    auto result = search->jlpt->get_words(level);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jlpt/voiced_words/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t level)
                                                                       {
    auto result = search->jlpt->get_voiced_words(level);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jlpt/word_by_id/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                     {
    auto result = search->jlpt->get_word_by_id(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/jlpt/id_by_word/<string>").methods("GET"_method)([search](const crow::request &req, crow::response &res, std::string word)
                                                                       {
    auto result = search->jlpt->get_id_by_word(urlDecode(word));
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    ////////////////////////////////////// KANJI_SVG ////////////////////////////////////////////////

    CROW_ROUTE(app, "/graphics/vector/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                     {
    auto result = search->graph->vector_graphics_for_code_point(id);
    res.write(result);
    res.end(); });

    CROW_ROUTE(app, "/graphics/radical_list/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t cp)
                                                                           {
    auto result = search->graph->radical_list_by_code_point(cp);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    ////////////////////////////////////// TATOEBA ////////////////////////////////////////////////

    CROW_ROUTE(app, "/examples/tatoeba_example/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                              {
    auto result = search->example->tatoeba_example(id);
    res.write(result);
    res.end(); });

    CROW_ROUTE(app, "/examples/tatoeba_translation_eng/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                                      {
    auto result = search->example->tatoeba_translation_eng(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/examples/tatoeba_translation_rus/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                                      {
    auto result = search->example->tatoeba_translation_rus(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/examples/audio_for_example/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                                {
    auto result = search->example->audio_for_example(id);
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/examples/url_for_audio_example/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                                    {
    auto result = search->example->url_for_audio_example(id);
    res.write(result);
    res.end(); });

    CROW_ROUTE(app, "/examples/author_for_audio_example/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                                       {
    auto result = search->example->author_for_audio_example(id);
    res.write(result);
    res.end(); });

    CROW_ROUTE(app, "/examples/license_for_audio_example/<uint>").methods("GET"_method)([search](const crow::request &req, crow::response &res, uint32_t id)
                                                                                        {
    auto result = search->example->license_for_audio_example(id);
    res.write(result);
    res.end(); });

    CROW_ROUTE(app, "/examples/examples_for_plain_form/<string>").methods("GET"_method)([search](const crow::request &req, crow::response &res, std::string plain_form)
                                                                                        {
    auto result = search->example->examples_for_plain_form(urlDecode(plain_form));
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });

    CROW_ROUTE(app, "/examples/voiced_examples_for_plain_form/<string>").methods("GET"_method)([search](const crow::request &req, crow::response &res, std::string plain_form)
                                                                                               {
    auto result = search->example->voiced_examples_for_plain_form(urlDecode(plain_form));
    nlohmann::json j_array(result);
    res.write(j_array.dump());
    res.end(); });
  }
} // namespace DictManagementRoutes