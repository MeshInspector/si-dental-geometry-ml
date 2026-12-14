#pragma once
#include <Geometry/exports.h>
#include <string_view>


// tooth classes the first ML stage can predict: the values repeat "class_id" of the network answer
// and the names repeat its "class_name" (see stage1_occlusal_model_v3 in the ml-ios-segmentation repo)
enum class ToothClass : int
{
    Unknown = -1,
    Molar = 0,
    Premolar = 1,
    Canine = 2,
    UpperCentralIncisor = 3,
    UpperLateralIncisor = 4,
    LowerIncisor = 5
};

// the network's "class_name" for the given class; "unknown" for ToothClass::Unknown
[[nodiscard]] GEOMETRY_API std::string_view toString( ToothClass cls );

// the class with the given network "class_name"; ToothClass::Unknown if the name is not recognized
[[nodiscard]] GEOMETRY_API ToothClass toToothClass( std::string_view className );

// the class with the given network "class_id"; ToothClass::Unknown if the id is out of range
[[nodiscard]] GEOMETRY_API ToothClass toToothClass( int classId );

// predicted class for one color-segment (from the network's instances[])
struct SegmentClass
{
    ToothClass toothClass = ToothClass::Unknown; // Unknown if no instance matched the segment color
    float confidence = 0.f;
    int fdi = 0;
};

// which jaw a tooth class belongs to; Unknown until a class that is specific to one jaw is met
enum JawType
{
    Lower,
    Upper,
    Unknown
};

inline JawType toJawType( ToothClass toothClass )
{
    if ( toothClass == ToothClass::UpperCentralIncisor || toothClass == ToothClass::UpperLateralIncisor )
        return JawType::Upper;
    else if ( toothClass == ToothClass::LowerIncisor )
        return JawType::Lower;
    return JawType::Unknown;
}
