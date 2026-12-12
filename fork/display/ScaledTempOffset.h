#ifndef SCALED_TEMP_OFFSET_H
#define SCALED_TEMP_OFFSET_H

// The Temperature Offset setting is the boiler-to-group-head loss at brew temperature. That loss comes from the group head
// sitting in a room at about AMBIENT_C, so it shrinks with the temperature: a cold machine has none. Upstream applies the
// offset whole at every temperature, which shows a cold machine at room temperature minus the offset.
//
// Here the shown (group) temperature G and the boiler temperature B are linear around AMBIENT_C up to REFERENCE_C:
//   G - AMBIENT_C = (B - AMBIENT_C) * k,  k = (REFERENCE_C - AMBIENT_C) / (REFERENCE_C - AMBIENT_C + offset)
// so the offset is 0 at AMBIENT_C and whole at REFERENCE_C. Above REFERENCE_C (steam) it stays whole, as upstream applies
// it, and below AMBIENT_C it is 0. toBoiler() is the exact inverse of toShown(), so the shown temperature settles on the
// target. Put another way, the setpoint is target + offset * (target - AMBIENT_C) / SPAN_C. An offset of -(REFERENCE_C -
// AMBIENT_C) or less cannot scale and is applied whole. Pure, no Arduino: test/fork/test_scaled_temp_offset.
namespace ScaledTempOffset {

constexpr float AMBIENT_C = 25.0f;
constexpr float REFERENCE_C = 95.0f;
constexpr float SPAN_C = REFERENCE_C - AMBIENT_C;

inline bool scales(float offset) { return SPAN_C + offset > 0.0f; }

// The shown temperature for a boiler reading.
inline float toShown(float boiler, float offset) {
    if (!scales(offset))
        return boiler - offset;
    if (boiler <= AMBIENT_C)
        return boiler;
    if (boiler >= REFERENCE_C + offset)
        return boiler - offset;
    return AMBIENT_C + (boiler - AMBIENT_C) * SPAN_C / (SPAN_C + offset);
}

// The boiler setpoint for a shown target.
inline float toBoiler(float target, float offset) {
    if (!scales(offset))
        return target + offset;
    if (target <= AMBIENT_C)
        return target;
    if (target >= REFERENCE_C)
        return target + offset;
    return AMBIENT_C + (target - AMBIENT_C) * (SPAN_C + offset) / SPAN_C;
}

} // namespace ScaledTempOffset

#endif // SCALED_TEMP_OFFSET_H
