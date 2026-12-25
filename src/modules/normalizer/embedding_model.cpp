#include "modules/normalizer/embedding_model.h"

#include <llama.h>

#include <algorithm>
#include <climits>
#include <cstdio>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace prices {
    namespace {

        void LogWarningsAndErrors(enum ggml_log_level level, const char* text, void*) {
            if (level >= GGML_LOG_LEVEL_WARN) {
                std::fputs(text, stderr);
            }
        }

        struct BackendRuntime {
                BackendRuntime() {
                    llama_log_set(LogWarningsAndErrors, nullptr);
                    llama_backend_init();
                }

                ~BackendRuntime() {
                    llama_backend_free();
                }
        };

        BackendRuntime& GetBackendRuntime() {
            static BackendRuntime runtime;
            return runtime;
        }

    }  // namespace

    struct EmbeddingModel::Impl {
            llama_model* model{};
            llama_context* context{};
            const llama_vocab* vocab{};
            std::int32_t embedding_size{};
            std::mutex mutex;

            explicit Impl(const std::filesystem::path& model_path) {
                if (!std::filesystem::is_regular_file(model_path)) {
                    throw std::runtime_error("Embedding model file does not exist: " + model_path.string());
                }

                (void)GetBackendRuntime();

                auto model_params = llama_model_default_params();
                // Zero GPU layers alone still initializes Metal on macOS.
                ggml_backend_dev_t cpu_only[] = {nullptr};
                model_params.devices = cpu_only;
                model_params.n_gpu_layers = 0;
                const auto native_path = model_path.string();
                model = llama_model_load_from_file(native_path.c_str(), model_params);
                if (model == nullptr) {
                    throw std::runtime_error("Cannot load embedding model: " + native_path);
                }

                auto context_params = llama_context_default_params();
                context_params.n_ctx = 512;
                context_params.n_batch = 512;
                context_params.n_ubatch = 512;
                context_params.n_seq_max = 1;
                context_params.embeddings = true;
                context_params.pooling_type = LLAMA_POOLING_TYPE_LAST;
                context_params.attention_type = LLAMA_ATTENTION_TYPE_CAUSAL;
                context = llama_init_from_model(model, context_params);
                if (context == nullptr) {
                    llama_model_free(model);
                    model = nullptr;
                    throw std::runtime_error("Cannot initialize embedding model context");
                }

                vocab = llama_model_get_vocab(model);
                embedding_size = llama_model_n_embd_out(model);
                if (embedding_size <= 0) {
                    embedding_size = llama_model_n_embd(model);
                }
                if (vocab == nullptr || embedding_size <= 0) {
                    llama_free(context);
                    llama_model_free(model);
                    context = nullptr;
                    model = nullptr;
                    throw std::runtime_error("Embedding model has no usable vocabulary or output size");
                }
            }

            ~Impl() {
                if (context != nullptr) llama_free(context);
                if (model != nullptr) llama_model_free(model);
            }

            std::vector<float> GetEmbedding(std::string_view text) {
                if (text.empty()) {
                    throw std::invalid_argument("Cannot embed an empty string");
                }
                if (text.size() > static_cast<std::size_t>(INT_MAX)) {
                    throw std::length_error("Text is too long to tokenize");
                }

                std::lock_guard lock(mutex);
                const auto token_count = llama_tokenize(
                    vocab,
                    text.data(),
                    static_cast<std::int32_t>(text.size()),
                    nullptr,
                    0,
                    true,
                    false);
                if (token_count >= 0 || token_count == INT_MIN) {
                    throw std::runtime_error("Cannot determine token count for input text");
                }

                std::vector<llama_token> tokens(static_cast<std::size_t>(-token_count));
                const auto tokenized = llama_tokenize(
                    vocab,
                    text.data(),
                    static_cast<std::int32_t>(text.size()),
                    tokens.data(),
                    static_cast<std::int32_t>(tokens.size()),
                    true,
                    false);
                if (tokenized <= 0) {
                    throw std::runtime_error("Cannot tokenize input text");
                }
                tokens.resize(static_cast<std::size_t>(tokenized));
                if (tokens.size() > llama_n_batch(context)) {
                    throw std::length_error("Input text exceeds the embedding context batch size");
                }

                llama_memory_clear(llama_get_memory(context), true);
                auto* batch = llama_batch_ext_init(context);
                if (batch == nullptr) {
                    throw std::runtime_error("Cannot allocate llama.cpp batch");
                }

                try {
                    for (std::size_t i = 0; i < tokens.size(); ++i) {
                        const auto index = llama_batch_ext_add_token(batch, 0, tokens[i]);
                        if (index < 0) {
                            throw std::runtime_error("Cannot add token to llama.cpp batch");
                        }
                        const auto position = static_cast<llama_pos>(i);
                        if (!llama_batch_ext_set_pos(batch, index, &position)) {
                            throw std::runtime_error("Cannot set token position in llama.cpp batch");
                        }
                        if (!llama_batch_ext_set_output_embd(batch, index, true)) {
                            throw std::runtime_error("Cannot request embedding output from llama.cpp");
                        }
                    }

                    if (llama_process(context, LLAMA_PROCESS_TYPE_DECODE, batch) != 0) {
                        throw std::runtime_error("llama.cpp failed to process input text");
                    }
                } catch (...) {
                    llama_batch_ext_free(batch);
                    throw;
                }
                llama_batch_ext_free(batch);

                const auto* embedding = llama_get_embeddings_seq(context, 0);
                if (embedding == nullptr) {
                    throw std::runtime_error(
                        "The model did not return a pooled embedding; check that it is an embedding model");
                }
                return {embedding, embedding + embedding_size};
            }
    };

    EmbeddingModel::EmbeddingModel(const std::filesystem::path& model_path)
        : impl_(std::make_unique<Impl>(model_path)) {}

    EmbeddingModel::~EmbeddingModel() = default;

    EmbeddingModel::EmbeddingModel(EmbeddingModel&&) noexcept = default;

    EmbeddingModel& EmbeddingModel::operator=(EmbeddingModel&&) noexcept = default;

    std::vector<float> EmbeddingModel::GetEmbedding(std::string_view text) {
        if (!impl_) {
            throw std::logic_error("EmbeddingModel has been moved from");
        }
        return impl_->GetEmbedding(text);
    }

}  // namespace prices
