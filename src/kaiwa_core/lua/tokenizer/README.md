It seems there's a little confusion in your question. The concept you're referring to is often associated with the "Longest Match Principle" or "Maximum Matching Method," commonly used in tokenizing Japanese text, among other languages.

Tokenizing languages with spaces, like English, is straightforward because spaces clearly demarcate word boundaries. But languages like Japanese don't use spaces between words, which makes tokenization more challenging. One popular method to tokenize Japanese text is the Maximum Matching Method.

Here's a simple explanation of the Maximum Matching Method:

    Start at the beginning of the sentence.
    Try to find the longest word in the dictionary that matches the beginning of the sentence.
    Once found, move to the end of that word and repeat the process until the end of the sentence.

For example, let's say you want to tokenize the Japanese sentence: "私は学生です" (which means "I am a student").

Using a simplified dictionary:

    私 (I)
    は (topic marker)
    学生 (student)
    です (copula)

The Maximum Matching would proceed as follows:

    The longest match for "私は学生です" is "私" (I).
    Moving on to "は学生です", the longest match is "は".
    Next, for "学生です", the longest match is "学生".
    Finally, for "です", the longest match is "です".

So, the sentence "私は学生です" is tokenized as "私", "は", "学生", and "です".

However, the method is not foolproof. There can be ambiguities where the longest word is not the correct word. Post-processing or other more sophisticated methods might be needed to refine the results.

This tokenization approach can be found in NLP toolkits like MeCab, a popular Japanese morphological analyzer. The COLING conference (an international conference on Computational Linguistics) has indeed seen discussions on Japanese tokenization, but the "Longest Match Principle" itself is a generic method, not specifically associated with COLING.