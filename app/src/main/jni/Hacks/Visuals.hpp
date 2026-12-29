//
// Strike Ops ESP - visuals
//

#ifndef IL2CPPANDROID_VISUALS_HPP
#define IL2CPPANDROID_VISUALS_HPP

#include "Includes/Draw.hpp"
#include "Hacks/Vars.h"
#include "Includes/Logger.h"
#include "Includes/obfuscate.h"
#include "UnityResolve/UnityResolve.hpp"

class Visuals {
public:
    static void Update(Draw draw, int screenWidth, int screenHeight);
    static void DrawEspEntities(Draw draw, int screenWidth, int screenHeight);

private:
    using Unity = UnityResolve::UnityType;
};

#endif //IL2CPPANDROID_VISUALS_HPP
