#ifndef SCHEME_PRO_FRAME_H
#define SCHEME_PRO_FRAME_H

#include "Datum.h"

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Frame {
    struct CompileEnv {
        CompileEnv* parent;
        std::vector<std::string> local_vars;
        std::unordered_map<std::string, std::string> introduced_aliases;

        CompileEnv();
        CompileEnv(CompileEnv*, const std::vector<std::string>&);
        std::pair<int, int> resolve(const std::string&) const;
        std::pair<int, int> add(const std::string&);
        void remove_last();
        bool is_global() const;
        void add_alias(const std::string&, const std::string&);
    };

    struct Env : std::enable_shared_from_this<Env> {
        explicit Env(std::shared_ptr<Env> = {});
        Datum_Utility::Datum get(int depth, int slot) const;
        void set(int depth, int slot, Datum_Utility::Datum);
        void add(Datum_Utility::Datum);
        
        std::size_t slot_count() const {
            return slots.size();
        }

    private:
        std::shared_ptr<Env> parent_;
        std::vector<Datum_Utility::Datum> slots;
    };
}

#endif
