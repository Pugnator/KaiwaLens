#include <array>
#include <string>

/*
   base64.cpp and base64.h

   Copyright (C) 2004-2008 René Nyffenegger

   This source code is provided 'as-is', without any express or implied
   warranty. In no event will the author be held liable for any damages
   arising from the use of this software.

   Permission is granted to anyone to use this software for any purpose,
   including commercial applications, and to alter it and redistribute it
   freely, subject to the following restrictions:

   1. The origin of this source code must not be misrepresented; you must not
      claim that you wrote the original source code. If you use this source code
      in a product, an acknowledgment in the product documentation would be
      appreciated but is not required.

   2. Altered source versions must be plainly marked as such, and must not be
      misrepresented as being the original source code.

   3. This notice may not be removed or altered from any source distribution.

   René Nyffenegger rene.nyffenegger@adp-gmbh.ch

*/

static const std::string base64_chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                        "abcdefghijklmnopqrstuvwxyz"
                                        "0123456789+/";

// NOSONAR — base64 bit manipulation is clearer with unsigned char
static inline bool is_base64(unsigned char c)
{
    return (isalnum(c) || (c == '+') || (c == '/'));
}

// NOSONAR — base64 bit manipulation is clearer with unsigned char
std::string base64_encode(char const *bytes_to_encode, size_t in_len)
{
    std::string ret;
    std::size_t i = 0;
    std::array<unsigned char, 3> char_array_3{}; // NOSONAR
    std::array<unsigned char, 4> char_array_4{}; // NOSONAR

    while (in_len--)
    {
        char_array_3[i] = static_cast<unsigned char>(*bytes_to_encode);
        ++i;
        ++bytes_to_encode;
        if (i == 3)
        {
            char_array_4[0] = (char_array_3[0] & 0xfc) >> 2; // NOSONAR
            char_array_4[1] = static_cast<unsigned char>(((char_array_3[0] & 0x03) << 4) +
                                                         ((char_array_3[1] & 0xf0) >> 4)); // NOSONAR
            char_array_4[2] = static_cast<unsigned char>(((char_array_3[1] & 0x0f) << 2) +
                                                         ((char_array_3[2] & 0xc0) >> 6)); // NOSONAR
            char_array_4[3] = char_array_3[2] & 0x3f;                                      // NOSONAR

            for (i = 0; (i < 4); i++)
            {
                ret += base64_chars[char_array_4[i]];
            }
            i = 0;
        }
    }

    if (i)
    {
        for (std::size_t j = i; j < 3; j++)
        {
            char_array_3[j] = '\0';
        }

        char_array_4[0] = (char_array_3[0] & 0xfc) >> 2; // NOSONAR
        char_array_4[1] =
            static_cast<unsigned char>(((char_array_3[0] & 0x03) << 4) + ((char_array_3[1] & 0xf0) >> 4)); // NOSONAR
        char_array_4[2] =
            static_cast<unsigned char>(((char_array_3[1] & 0x0f) << 2) + ((char_array_3[2] & 0xc0) >> 6)); // NOSONAR
        char_array_4[3] = char_array_3[2] & 0x3f;                                                          // NOSONAR

        for (std::size_t j = 0; (j < i + 1); j++)
        {
            ret += base64_chars[char_array_4[j]];
        }

        while (i++ < 3)
        {
            ret += '=';
        }
    }

    return ret;
}

// NOSONAR — base64 bit manipulation is clearer with unsigned char
std::string base64_decode(std::string const &encoded_string)
{
    std::size_t in_len = encoded_string.size();
    std::size_t i = 0;
    std::size_t in_ = 0;
    std::array<unsigned char, 4> char_array_4{}; // NOSONAR
    std::array<unsigned char, 3> char_array_3{}; // NOSONAR
    std::string ret;

    while (in_len-- && (encoded_string[in_] != '=') && is_base64(static_cast<unsigned char>(encoded_string[in_])))
    {
        char_array_4[i] = static_cast<unsigned char>(encoded_string[in_]);
        ++i;
        ++in_;
        if (i == 4)
        {
            for (i = 0; i < 4; i++)
            {
                char_array_4[i] = static_cast<unsigned char>(base64_chars.find(static_cast<char>(char_array_4[i])));
            }

            char_array_3[0] =
                static_cast<unsigned char>((char_array_4[0] << 2) + ((char_array_4[1] & 0x30) >> 4)); // NOSONAR
            char_array_3[1] =
                static_cast<unsigned char>(((char_array_4[1] & 0xf) << 4) + ((char_array_4[2] & 0x3c) >> 2)); // NOSONAR
            char_array_3[2] = static_cast<unsigned char>(((char_array_4[2] & 0x3) << 6) + char_array_4[3]);   // NOSONAR

            for (i = 0; (i < 3); i++)
            {
                ret += static_cast<char>(char_array_3[i]);
            }
            i = 0;
        }
    }

    if (i)
    {
        for (std::size_t j = i; j < 4; j++)
        {
            char_array_4[j] = 0;
        }

        for (std::size_t j = 0; j < 4; j++)
        {
            char_array_4[j] = static_cast<unsigned char>(base64_chars.find(static_cast<char>(char_array_4[j])));
        }

        char_array_3[0] =
            static_cast<unsigned char>((char_array_4[0] << 2) + ((char_array_4[1] & 0x30) >> 4)); // NOSONAR
        char_array_3[1] =
            static_cast<unsigned char>(((char_array_4[1] & 0xf) << 4) + ((char_array_4[2] & 0x3c) >> 2)); // NOSONAR
        char_array_3[2] = static_cast<unsigned char>(((char_array_4[2] & 0x3) << 6) + char_array_4[3]);   // NOSONAR

        for (std::size_t j = 0; (j < i - 1); j++)
        {
            ret += static_cast<char>(char_array_3[j]);
        }
    }

    return ret;
}