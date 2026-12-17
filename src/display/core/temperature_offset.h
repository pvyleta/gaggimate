#ifndef TEMPERATURE_OFFSET_H
#define TEMPERATURE_OFFSET_H

// The temperature offset is the drop from the boiler sensor to the water at the group head, which users measure at
// brewing temperature. The drop comes from heat lost to the room, so it shrinks as the machine cools and is gone at room
// temperature. A constant offset would show a cold machine well below room temperature.
//
// Below FULL_FROM_C the offset is scaled linearly, from nothing at AMBIENT_C to all of it at FULL_FROM_C. From
// FULL_FROM_C up it applies whole, so brew, hot water and steam setpoints are the same as with a constant offset.
// boilerSetpoint() is the inverse of shownTemperature(), so the shown temperature settles on the target.
namespace TemperatureOffset {

constexpr float AMBIENT_C = 25.0f; // assumed room temperature
constexpr float FULL_FROM_C = 80.0f;
constexpr float SPAN_C = FULL_FROM_C - AMBIENT_C;

// A negative offset this large would make the scaled range run backwards; it is applied whole instead.
inline bool scales(float offset) { return SPAN_C + offset > 0.0f; }

inline float shownTemperature(float boiler, float offset) {
    if (!scales(offset) || boiler >= FULL_FROM_C + offset)
        return boiler - offset;
    if (boiler <= AMBIENT_C)
        return boiler;
    return AMBIENT_C + (boiler - AMBIENT_C) * SPAN_C / (SPAN_C + offset);
}

inline float boilerSetpoint(float target, float offset) {
    if (!scales(offset) || target >= FULL_FROM_C)
        return target + offset;
    if (target <= AMBIENT_C)
        return target;
    return AMBIENT_C + (target - AMBIENT_C) * (SPAN_C + offset) / SPAN_C;
}

} // namespace TemperatureOffset

#endif // TEMPERATURE_OFFSET_H
