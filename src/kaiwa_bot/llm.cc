#include <llama.h>
#include <log.hpp>
#include <vector>
#include <string>
#include <cstdint>
#include <algorithm>

static void llamaLogCallbackNull(ggml_log_level level, const char *text, void *user_data)
{
    (void)level;
    (void)text;
    (void)user_data;
}

std::string loadGrammar(const std::string &filePath)
{
    std::ifstream file(filePath);
    if (!file.is_open())
    {
        LOG_INFO("Failed to open grammar file: {}\n", filePath);
        return "";
    }
    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();
    return content;
}

void llm_smoke_test()
{
    ggml_backend_load_all(); // ok if present
    llama_backend_init();    // new-ish API
    llama_numa_init(GGML_NUMA_STRATEGY_DISABLED);
    llama_log_set(llamaLogCallbackNull, nullptr);

    // ---- Load model ----
    llama_model_params modelParams = llama_model_default_params();
    const std::string modelPath = "/mnt/h/Models/Llama-3.2-3B-Instruct-Q6_K.gguf";
    llama_model *model = llama_model_load_from_file(modelPath.c_str(), modelParams);
    if (!model)
    {
        fprintf(stderr, "Failed to load model from %s\n", modelPath.c_str());
        llama_backend_free();
    }
    const llama_vocab *vocab = llama_model_get_vocab(model);

    std::string prompt_text = "User: I gave you a cookie.\n\nPlease respond in JSON format with your reply, mood, and intent";

    std::vector<llama_token> prompt_tokens;
    {
        // add BOS explicitly (common for llama-* models)
        const llama_token bos = llama_vocab_bos(vocab);
        if (bos != -1)
            prompt_tokens.push_back(bos);

        // ask tokenizer for token count first
        int n_needed = -llama_tokenize(
            vocab,
            prompt_text.c_str(),
            (int)prompt_text.size(),
            nullptr, 0,
            /*add_special*/ true,
            /*parse_special*/ true);
        if (n_needed < 0)
        {
            fprintf(stderr, "Failed to count tokens\n");
            llama_model_free(model);
            llama_backend_free();
            return;
        }
        size_t base = prompt_tokens.size();
        prompt_tokens.resize(base + n_needed);

        int n_got = llama_tokenize(
            vocab,
            prompt_text.c_str(),
            (int)prompt_text.size(),
            prompt_tokens.data() + base,
            n_needed,
            /*add_special*/ true,
            /*parse_special*/ true);
        if (n_got < 0)
        {
            fprintf(stderr, "Failed to tokenize prompt\n");
            llama_model_free(model);
            llama_backend_free();
            return;
        }
    }

    // ---- Context params ----
    int n_predict = 1; // how many tokens to generate
    llama_context_params ctx_params = llama_context_default_params();
    ctx_params.n_ctx = std::max<int>(512, (int)prompt_tokens.size() + n_predict + 16);
    ctx_params.n_batch = std::min(512, (int)ctx_params.n_ctx); // decode batch
    ctx_params.no_perf = false;

    llama_context *ctx = llama_init_from_model(model, ctx_params);
    if (!ctx)
    {
        fprintf(stderr, "Failed to create context\n");
        llama_model_free(model);
        llama_backend_free();
        return;
    }

    auto sparams = llama_sampler_chain_default_params();
    sparams.no_perf = false;
    llama_sampler *smpl = llama_sampler_chain_init(sparams);

    std::string grammar = loadGrammar("grammar.gbnf");

    llama_sampler *smpl_grammar = llama_sampler_init_grammar(vocab, grammar.c_str(), "root");

    llama_sampler_chain_add(smpl, smpl_grammar);
    // Greedy is fine for a yes/no test
    llama_sampler_chain_add(smpl, llama_sampler_init_greedy());
    // (Optionally add temp/top-p etc. before greedy if you want stochasticity)

    // ---- First batch = the prompt ----
    llama_batch batch = llama_batch_get_one(prompt_tokens.data(),
                                            (int)prompt_tokens.size());

    const auto t_start = ggml_time_us();
    int n_decode = 0;

    llama_token tok = llama_sampler_sample(smpl, ctx, -1);
    llama_sampler_accept(smpl, tok);
    char buf[64];
    int n = llama_token_to_piece(vocab, tok, buf, sizeof(buf), 0, true);
    std::string piece(buf, n);
    auto it = std::find_if(piece.begin(), piece.end(), ::isdigit);
    if (it != piece.end())
    {
        putchar(*it);
        putchar('\n');
    }

    const auto t_end = ggml_time_us();
    double dt = (t_end - t_start) / 1e6;
    fprintf(stderr, "decoded %d tokens in %.2f s (%.2f t/s)\n",
            n_decode, dt, n_decode / std::max(1e-6, dt));

    llama_perf_sampler_print(smpl);
    llama_perf_context_print(ctx);

    llama_sampler_free(smpl);
    llama_free(ctx);
    llama_model_free(model);
    llama_backend_free();
}