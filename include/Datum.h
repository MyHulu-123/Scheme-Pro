//
// Created by Albus on 2026/11/29.
//

#ifndef SCHEME_PRO_DATUM_H
#define SCHEME_PRO_DATUM_H
#include <iostream>
#include <memory>
#include <string>
#include <vector>
namespace Datum_Utility
{
    enum class Datum_Type
    {
        D_Boolean,
        D_Integer,
        D_Rational,
        D_Character,
        D_String,
        D_Symbol,
        D_Pair,
        D_NIL,
        // D_vector,
        D_Primitive,
        D_Closure,
        D_Void,
    };
    class DatumBase{
    public:
        Datum_Type type;
        virtual ~DatumBase() = default;
        virtual void write(std::ostream& out) const ;
        [[nodiscard]]Datum_Type getType() const {return type;}
    protected:
        DatumBase(Datum_Type type): type(type) {}
    };
    class Datum{
    public:
        std::shared_ptr<DatumBase> base;
        Datum(DatumBase *);
        explicit Datum(std::shared_ptr<DatumBase>);
        DatumBase* operator->();
        DatumBase& operator*();
        DatumBase* get();
        [[nodiscard]]Datum_Type getType() const;
    };
    template<typename T,Datum_Type D>
    struct DatumTemplate:DatumBase{
        T value;
        DatumTemplate(T val):DatumBase(D),value(val){};
        void write(std::ostream&) const override;
    };
    using BooleanDatum = DatumTemplate<bool,Datum_Type::D_Boolean>;
    using CharacterDatum = DatumTemplate<char,Datum_Type::D_Character>;
    using StringDatum = DatumTemplate<std::string,Datum_Type::D_String>;
    using SymbolDatum = DatumTemplate<std::string,Datum_Type::D_Symbol>;
    using IntegerDatum = DatumTemplate<int,Datum_Type::D_Integer>;
    // using InexactNumberDatum = DatumTemplate<double,Datum_Type::D_Number>;
    using RationalNumberDatum = DatumTemplate<std::pair<int,int>,Datum_Type::D_Rational>;
    using PairDatum = DatumTemplate<std::pair<Datum,Datum>,Datum_Type::D_Pair>;

    struct VoidDatum:DatumBase
    {
        VoidDatum():DatumBase(Datum_Type::D_Void){};
        void write(std::ostream&) const override;
    };
    // using VectorDatum = DatumTemplate<std::vector<Datum>,Datum_Type::D_vector>;

    struct NilDatum : DatumBase {
        NilDatum(const NilDatum&) = delete;
        NilDatum& operator=(const NilDatum&) = delete;

        void write(std::ostream& out) const override;

    private:
        NilDatum() : DatumBase(Datum_Type::D_NIL) {}
        friend struct NilAccessor;
    };

    struct NilAccessor {
        static const Datum& nil_datum() {
            static const Datum the_nil = [] {
                static const NilDatum the_obj;
                return Datum(std::shared_ptr<DatumBase>(
                    const_cast<DatumBase*>(static_cast<const DatumBase*>(&the_obj)),
                    [](DatumBase*) {}
                ));
            }();
            return the_nil;
        }
    };
}
#endif //SCHEME_PRO_DATUM_H
