//
// Created by Albus on 2026/11/29.
//
#include "Datum.h"
namespace Datum_Utility
{
    void DatumBase::write(std::ostream&) const
    {
        throw std::logic_error("Writing is not supported for this datum type");
    }

    Datum::Datum(DatumBase* datum):base(datum){}
    Datum::Datum(std::shared_ptr<DatumBase> datum):base(std::move(datum)){}
    DatumBase* Datum::operator->(){return base.get();}
    DatumBase& Datum::operator*(){return *base;}
    DatumBase* Datum::get(){return base.get();}
    Datum_Type Datum::getType() const {return base->getType();}
    template <>
   void BooleanDatum::write(std::ostream& out) const
    {
        out << (value ? "#t" : "#f");
    }

    template<>
    void CharacterDatum::write(std::ostream& out) const
    {
        out << "#\\" << value;
    }

    template<>
    void StringDatum::write(std::ostream& out) const
    {
        out << "\"" << value << "\"";
    }

    template<>
    void SymbolDatum::write(std::ostream& out) const
    {
        out << value;
    }

    template<>
    void IntegerDatum::write(std::ostream& out) const
    {
        out << value;
    }

    template<>
    void RationalNumberDatum::write(std::ostream& out) const
    {
        out << value.first << "/" << value.second;
    }

    template<>
    void PairDatum::write(std::ostream& out) const
    {
        out << "(";
        Datum current = Datum(new PairDatum(value));
        while (current.base->getType() == Datum_Type::D_Pair)
        {
            auto listDatum = std::static_pointer_cast<PairDatum>(current.base);
            listDatum->value.first.base->write(out);
            current = listDatum->value.second;
            if (current.base->getType() == Datum_Type::D_Pair)
            {
                out << " ";
            }
        }
        if (current.base->getType() != Datum_Type::D_NIL)
        {
            out << " . ";
            current.base->write(out);
        }
        out << ")";
    }

    void VoidDatum::write(std::ostream& out) const
    {
        out << "#<void>";
    }

    void NilDatum::write(std::ostream& out) const
    {
        out << "()";
    }
}
