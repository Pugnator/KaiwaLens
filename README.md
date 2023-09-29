[![Linux CI](https://github.com/Pugnator/libwaka/actions/workflows/linux_build.yml/badge.svg)](https://github.com/Pugnator/libwaka/actions/workflows/linux_build.yml)
[![Windows CI](https://github.com/Pugnator/libwaka/actions/workflows/windows_build.yml/badge.svg)](https://github.com/Pugnator/libwaka/actions/workflows/windows_build.yml)
[![QT CI](https://github.com/Pugnator/libwaka/actions/workflows/qt_build.yml/badge.svg)](https://github.com/Pugnator/libwaka/actions/workflows/qt_build.yml)

## What is it

An attempt to learn NLP (Natural Language Processing) via hacking.  
It's not intended to be used in something more than just to learn NLP and Japanese language nuances.  


## Targets:

- [x] Japanese language dictionaries compiler.
- [x] Cross-search for the resulting unified database.
- [x] QT based GUI for the above.
- [ ] Morphological inflection generation.
- [ ] Basic grammar manipulations like stemming, conjugation back and forth.
- [ ] Analytical string tokenizer using Maximum Matching Method.
- [x] Lua bindings
- [ ] Telegram bot to use it all


## Build

Waka uses CMake to support cross-platform building. Install CMake before proceeding. The basic steps to build are:

 * Navigate into the source directory, create build folder and run CMake:
 ```Shell
 cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DWAKA_WITH_TESTS=OFF -DWAKA_WITH_QT_GUI=OFF -DWAKA_WITH_CMDTOOL=ON
 ```

 * Build: 
 ```Shell
 cmake --build build --clean-first
 ```


## Attributions
This app uses the following files in conformance to their respective licences:

**JMdict** ([CC BY-SA 3](https://creativecommons.org/licenses/by-sa/3.0/))  
Copyright Jim Breen & The Electronic Dictionary Research and Development Group  
Licence URL: http://www.edrdg.org/edrdg/licence.html  
Source File URL: http://ftp.edrdg.org/pub/Nihongo/JMdict.gz _(JMdict)_

**KANJIDIC2** ([CC BY-SA 3](https://creativecommons.org/licenses/by-sa/3.0/))  
Copyright Jim Breen & The Electronic Dictionary Research and Development Group  
Licence URL: http://www.edrdg.org/edrdg/licence.html  
Source File URL: http://ftp.edrdg.org/pub/Nihongo/kanjidic2.xml.gz _(kanjidic2.xml)_  

**KanjiVG** ([CC BY-SA 3](https://creativecommons.org/licenses/by-sa/3.0/))  
Copyright Ulrich Apel  
Licence URL: http://kanjivg.tagaini.net/  
Source File URL: https://github.com/KanjiVG/kanjivg/

**Tatoeba** ([CC-BY 2.0 FR](https://creativecommons.org/licenses/by/2.0/fr/deed.en))  
Source File URL: https://tatoeba.org


## External libraries used:

**Google Test suite**
**libXml 2**
**sqlite3**
**SQLiteCpp**
**miniz**
**zlib**
**fmt**
**curl**
**Lua**


## Books and articles I want to mention:

**"A Probabilistic Approach to Japanese Lemmatization"** by Satoshi Sekine and Ellen Riloff: 
This article presents a probabilistic method for morpheme-based lemmatization of Japanese using a large-scale corpus.

**"Unsupervised Morpheme-Based Lemmatization of Japanese"** by Sosuke Kobayashi and Jun'ichi Tsujii: 
This article describes an unsupervised method for morpheme-based lemmatization of Japanese using a combination of rule-based and machine learning techniques.

**"Morpheme-Based Lemmatization of Japanese"** by Koichi Takeda and Daisuke Bekki: 
This article presents a method for morpheme-based lemmatization of Japanese using a combination of rule-based and dictionary-based approaches.

**"Japanese Natural Language Processing"** by Akira Ishikawa: 
This book provides an overview of various techniques for natural language processing of Japanese, including morpheme-based lemmatization.
