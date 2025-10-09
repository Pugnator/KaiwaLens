#pragma once

#include "crow.h"
#include "crow/middlewares/session.h"
#include "kaiwalens.hpp"
#include "logger/log.hpp"
#include "json_utils.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace
{
  namespace JsonUtil = KaiwaServer::JsonUtil;

  void assignStringArray(crow::json::wvalue &target, const char *key, const std::vector<std::string> &values)
  {
    crow::json::wvalue::list list;
    list.reserve(values.size());
    for (const auto &value : values)
    {
      list.emplace_back(value);
    }
    target[key] = crow::json::wvalue(std::move(list));
  }

  Training::JlptTraining &getTrainer(uint32_t level)
  {
    static std::mutex trainerMutex;
    static std::unordered_map<uint32_t, Training::JlptTraining::Ptr> trainers;

    std::scoped_lock lock(trainerMutex);
    auto it = trainers.find(level);
    if (it == trainers.end())
    {
      auto trainer = std::make_unique<Training::JlptTraining>(level);
      it = trainers.emplace(level, std::move(trainer)).first;
    }
    return *it->second;
  }

  Grammar::BaseInflector::Ptr createInflectorForType(const std::string &typeName, const std::string &plainForm, std::string &resolvedType)
  {
    auto lowered = typeName;
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), [](unsigned char c)
                   { return static_cast<char>(std::tolower(c)); });

    if (lowered == "ichidan")
    {
      resolvedType = "ichidan";
      auto inflector = std::make_unique<Grammar::IchidanInflector>();
      inflector->plainForm(plainForm);
      return inflector;
    }
    if (lowered == "godan")
    {
      resolvedType = "godan";
      auto inflector = std::make_unique<Grammar::GodanInflector>();
      inflector->plainForm(plainForm);
      return inflector;
    }
    if (lowered == "copula")
    {
      resolvedType = "copula";
      auto inflector = std::make_unique<Grammar::CopulaInflector>();
      inflector->plainForm(plainForm);
      return inflector;
    }
    if (lowered == "adjective")
    {
      resolvedType = "adjective";
      auto inflector = std::make_unique<Grammar::AdjectiveInflector>();
      inflector->plainForm(plainForm);
      return inflector;
    }
    if (lowered == "adverb")
    {
      resolvedType = "adverb";
      auto inflector = std::make_unique<Grammar::AdverbInflector>();
      inflector->plainForm(plainForm);
      return inflector;
    }

    Grammar::AnyInflector any(plainForm);
    auto derived = any.createInflector();
    if (derived)
    {
      resolvedType = "auto";
    }
    return derived;
  }

  crow::json::wvalue buildInflectionTable(const std::string &plainForm, const std::string &typeName)
  {
    crow::json::wvalue result;
    result["plainForm"] = plainForm;

    std::string resolvedType;
    auto inflector = createInflectorForType(typeName, plainForm, resolvedType);
    if (!inflector)
    {
      result["error"] = "Could not infer inflector type for supplied plain form.";
      return result;
    }

    static const std::vector<std::pair<const char *, Grammar::BaseInflector &(Grammar::BaseInflector::*)()>> operations = {
        {"presentNegative", &Grammar::BaseInflector::presentNegative},
        {"pastPlain", &Grammar::BaseInflector::pastPlain},
        {"pastNegative", &Grammar::BaseInflector::pastNegative},
        {"presentNegativeContinuous", &Grammar::BaseInflector::presentNegativeContinous},
        {"presumptiveVolitional", &Grammar::BaseInflector::presumptiveVolitional},
        {"pastPresumptive", &Grammar::BaseInflector::pastPresumptive},
        {"passive", &Grammar::BaseInflector::passive},
        {"potential", &Grammar::BaseInflector::potential},
        {"causative", &Grammar::BaseInflector::causative},
        {"causativePassive", &Grammar::BaseInflector::causativePassive},
        {"polite", &Grammar::BaseInflector::politeForm},
        {"desire", &Grammar::BaseInflector::desire},
        {"easyToDo", &Grammar::BaseInflector::easyToDo},
        {"difficultyToDo", &Grammar::BaseInflector::difficultyToDo},
        {"excessiveness", &Grammar::BaseInflector::excessiveness},
        {"simultaneous", &Grammar::BaseInflector::simultaneous},
        {"politeImperative", &Grammar::BaseInflector::politeImparative},
        {"negative", &Grammar::BaseInflector::negative},
        {"past", &Grammar::BaseInflector::past},
        {"conjunctive", &Grammar::BaseInflector::conjunctive},
        {"imperative", &Grammar::BaseInflector::imperative}};

    crow::json::wvalue forms;
    forms["presentPlain"] = plainForm;

    for (const auto &operation : operations)
    {
      try
      {
        inflector->restart();
        (inflector.get()->*operation.second)();
        forms[operation.first] = inflector->String();
      }
      catch (const std::exception &ex)
      {
        forms[operation.first] = crow::json::wvalue::object();
        forms[operation.first]["error"] = ex.what();
      }
    }

  result["resolvedType"] = resolvedType;
  result["forms"] = std::move(forms);
    return result;
  }
} // namespace

namespace UtilityRoutes
{
  using Session = crow::SessionMiddleware<crow::InMemoryStore>;

  void initRoutes(crow::App<crow::CookieParser, Session> &app)
  {
    // Lua scripting helpers
    CROW_ROUTE(app, "/scripts/run").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                             {
      auto body = crow::json::load(req.body);
      if (!body)
      {
        JsonUtil::sendBadRequest(res, "Invalid JSON body");
        return;
      }
      auto path = JsonUtil::readStringField(body, res, "path");
      if (!path)
      {
        return;
      }
      bool success = runScriptFromTextFile(path->c_str());
    crow::json::wvalue response;
      response["success"] = success;
      response["message"] = success ? "Script executed successfully." : "Script execution failed.";
    JsonUtil::sendJsonResponse(res, std::move(response), success ? 200 : 500); });

    // Unicode helpers
    CROW_ROUTE(app, "/unicode/to-utf32").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                 {
      auto body = crow::json::load(req.body);
      if (!body)
      {
        JsonUtil::sendBadRequest(res, "Invalid JSON body");
        return;
      }
      auto text = JsonUtil::readStringField(body, res, "text");
      if (!text)
      {
        return;
      }
      auto utf32 = UnicodeConvert::toUTF32(*text);
      std::vector<uint32_t> codePoints;
      codePoints.reserve(utf32.size());
      for (char32_t c : utf32)
      {
        codePoints.push_back(static_cast<uint32_t>(c));
      }
    crow::json::wvalue response;
      response["codePoints"] = codePoints;
      response["count"] = static_cast<int>(codePoints.size());
    JsonUtil::sendJsonResponse(res, std::move(response), 200); });

    CROW_ROUTE(app, "/unicode/from-utf32").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                   {
      auto body = crow::json::load(req.body);
      if (!body)
      {
        JsonUtil::sendBadRequest(res, "Invalid JSON body");
        return;
      }
      if (!body.has("codePoints"))
      {
        JsonUtil::sendBadRequest(res, "Missing field 'codePoints'");
        return;
      }
      const auto &points = body["codePoints"];
      if (points.t() != crow::json::type::List)
      {
        JsonUtil::sendBadRequest(res, "'codePoints' must be an array");
        return;
      }
      std::u32string buffer;
      buffer.reserve(points.size());
      try
      {
        for (size_t i = 0; i < points.size(); ++i)
        {
          buffer.push_back(static_cast<char32_t>(points[i].i()));
        }
      }
      catch (const std::exception &)
      {
        JsonUtil::sendBadRequest(res, "Invalid value inside 'codePoints'");
        return;
      }

      std::string text = UnicodeConvert::fromUTF32(buffer);
      crow::json::wvalue response;
      response["text"] = text;
      response["length"] = static_cast<int>(text.size());
      JsonUtil::sendJsonResponse(res, std::move(response), 200); });

    // JLPT Training dispatcher
    CROW_ROUTE(app, "/training/jlpt/<uint>").methods("POST"_method)([](const crow::request &req, crow::response &res, uint32_t level)
                                                                     {
      auto body = crow::json::load(req.body);
      if (!body)
      {
        JsonUtil::sendBadRequest(res, "Invalid JSON body");
        return;
      }
      auto action = JsonUtil::readStringField(body, res, "action");
      if (!action)
      {
        return;
      }

      Training::JlptTraining *trainerPtr = nullptr;
      try
      {
        trainerPtr = &getTrainer(level);
      }
      catch (const std::exception &ex)
      {
        crow::json::wvalue response;
        response["error"] = ex.what();
    JsonUtil::sendJsonResponse(res, std::move(response), 500);
        return;
      }
      auto &trainer = *trainerPtr;

      crow::json::wvalue response;
      response["success"] = true;

      try
      {
        if (*action == "randomWord")
        {
          response["result"] = trainer.getRandomWord();
        }
        else if (*action == "randomKanaWord")
        {
          auto len = JsonUtil::readIntegralField<uint32_t>(body, res, "length");
          if (!len)
            return;
          double ratio = JsonUtil::readDoubleFieldOrDefault(body, "hiraganaPercentage", 0.5);
          response["result"] = trainer.getRandomKanaWord(*len, static_cast<float>(ratio));
        }
        else if (*action == "randomRomajiWord")
        {
          auto len = JsonUtil::readIntegralField<uint32_t>(body, res, "length");
          if (!len)
            return;
          response["result"] = trainer.getRandomRomajiWord(*len);
        }
        else if (*action == "randomKirijiWord")
        {
          auto len = JsonUtil::readIntegralField<uint32_t>(body, res, "length");
          if (!len)
            return;
          response["result"] = trainer.getRandomKirijiWord(*len);
        }
        else if (*action == "randomExampleForWord")
        {
          auto word = JsonUtil::readStringField(body, res, "word");
          if (!word)
            return;
          response["result"] = trainer.getRandomExampleForWord(*word);
        }
        else if (*action == "randomExampleId")
        {
          response["result"] = static_cast<int>(trainer.getRandomExampleIDForLevel());
        }
        else if (*action == "randomAudioExampleId")
        {
          response["result"] = static_cast<int>(trainer.getRandomAudioExampleIDForLevel());
        }
        else if (*action == "randomCounterSuffix")
        {
          response["result"] = static_cast<int>(trainer.getRandomCounterSuffix());
        }
        else if (*action == "counterDescription")
        {
          auto id = JsonUtil::readIntegralField<uint32_t>(body, res, "counterId");
          if (!id)
            return;
          assignStringArray(response, "result", trainer.getCounterDescription(*id));
        }
        else if (*action == "randomNumber")
        {
          response["result"] = static_cast<int64_t>(trainer.getRandomNumber());
        }
        else if (*action == "numberString")
        {
          auto number = JsonUtil::readIntegralField<uint64_t>(body, res, "number");
          if (!number)
            return;
          response["result"] = trainer.getNumberString(*number);
        }
        else if (*action == "numberFromKanjiString")
        {
          auto text = JsonUtil::readStringField(body, res, "kanjiNumber");
          if (!text)
            return;
          response["result"] = static_cast<int64_t>(trainer.getNumberFromKanjiString(*text));
        }
        else if (*action == "randomTranslations")
        {
          auto count = JsonUtil::readIntegralFieldOrDefault<uint32_t>(body, "count", 4);
          assignStringArray(response, "result", trainer.getRandomTranslation(count));
        }
        else if (*action == "examplesForWord")
        {
          auto word = JsonUtil::readStringField(body, res, "word");
          if (!word)
            return;
          assignStringArray(response, "result", trainer.getExamplesForWord(*word));
        }
        else if (*action == "wordTranslations")
        {
          auto word = JsonUtil::readStringField(body, res, "word");
          if (!word)
            return;
          assignStringArray(response, "result", trainer.getWordTranslations(*word));
        }
        else if (*action == "wordReadings")
        {
          auto word = JsonUtil::readStringField(body, res, "word");
          if (!word)
            return;
          assignStringArray(response, "result", trainer.getWordReadings(*word));
        }
        else if (*action == "quizTranslations")
        {
          auto word = JsonUtil::readStringField(body, res, "word");
          if (!word)
            return;
          auto count = JsonUtil::readIntegralFieldOrDefault<uint32_t>(body, "count", 4);
          assignStringArray(response, "result", trainer.prepareQuizTranslationsForWord(*word, count));
        }
        else if (*action == "quizReadings")
        {
          auto word = JsonUtil::readStringField(body, res, "word");
          if (!word)
            return;
          auto count = JsonUtil::readIntegralFieldOrDefault<uint32_t>(body, "count", 4);
          assignStringArray(response, "result", trainer.prepareQuizReadingsForWord(*word, count));
        }
        else
        {
          JsonUtil::sendBadRequest(res, "Unknown action");
          return;
        }
      }
      catch (const std::exception &ex)
      {
        crow::json::wvalue errorResponse;
        errorResponse["error"] = ex.what();
        JsonUtil::sendJsonResponse(res, std::move(errorResponse), 500);
        return;
      }

      JsonUtil::sendJsonResponse(res, std::move(response), 200); });

    // Grammar inflection helpers
    CROW_ROUTE(app, "/grammar/inflect").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                {
      auto body = crow::json::load(req.body);
      if (!body)
      {
        JsonUtil::sendBadRequest(res, "Invalid JSON body");
        return;
      }
      auto plain = JsonUtil::readStringField(body, res, "plainForm");
      if (!plain)
      {
        return;
      }
      std::string type = body.has("type") ? std::string(body["type"].s()) : std::string("auto");
      auto table = buildInflectionTable(*plain, type);
      if (table.count("error"))
      {
        JsonUtil::sendJsonResponse(res, std::move(table), 422);
        return;
      }
      JsonUtil::sendJsonResponse(res, std::move(table), 200); });
  }
} // namespace UtilityRoutes
