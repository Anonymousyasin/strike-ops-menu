//
// IButton widget (Java Menu renders via com.android.support.components.IButton,
// which reports presses through Preferences.changeFeatureInt(featNum, 0)).
//

#ifndef IL2CPPANDROID_IBUTTON_HPP
#define IL2CPPANDROID_IBUTTON_HPP

#include "BaseWidget.hpp"

class IButton : public BaseWidget {
public:
    IButton(int pId, const std::string& pName) {
        id = pId;
        type = "IButton";
        name = pName;
    }

    json ToJson() const override {
        return {
                {"id", id},
                {"type", type},
                {"name", name},
                {"description", description},
                {"enabled", enabled},
        };
    }
};

#endif // IL2CPPANDROID_IBUTTON_HPP
