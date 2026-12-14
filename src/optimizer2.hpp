#pragma once

#include "intermediate_code.hpp"

namespace citu
{
namespace ir
{

class Optimizer2
{
public:
    Program optimize(const Program& input) const;
};

}
}
