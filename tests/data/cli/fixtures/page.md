# A page for tools/check_engine_cli.py --self-test

Its cases: a folder of recordings each, held to this page.

## The answers

### The envelope

| Field | Type | Meaning |
|---|---|---|
| `v` | integer | the version |
| `ok` | boolean | answered |
| `result` | object | the answer |
| `error` | object | why not |
| `code`, `message` | string | the error's |

### split

| Field | Type | Meaning |
|---|---|---|
| `words` | array | the words |
| `text` | string | a word |
| `start`, `end` | integer | where it is |

### Errors

| Code | When |
|---|---|
| `bad_text` | the text is not UTF-8 |

## After the answers

| Field | Meaning |
|---|---|
| `colour` | named here, outside the answers: not a field of theirs |
