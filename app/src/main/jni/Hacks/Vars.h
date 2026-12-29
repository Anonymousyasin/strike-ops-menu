//
// Strike Ops ESP - feature variables
//

#pragma once
namespace Vars {
    struct PlayerData_t {
        bool espBox   = false;
        bool espLine  = false;
        int  espColor = 0;
    };

    inline PlayerData_t PlayerData;
}
