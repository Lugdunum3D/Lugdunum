#pragma once

#include <lug/Graphics/Export.hpp>
#include <lug/Graphics/Render/DirtyObject.hpp>
#include <lug/Graphics/Resource.hpp>
#include <lug/Math/Constant.hpp>
#include <lug/Math/Vector.hpp>

namespace lug {
namespace Graphics {

// For friend
namespace Builder {
class Light;
} // Builder

namespace Scene {
class Node;
} // Scene

namespace Render {

// Values are uploaded to shadowBlock.filterMode in forward/shader.frag.
enum class ShadowFilter : uint8_t {
    Hard = 0,
    PCF2x2 = 1,
    PCF3x3 = 2
};

/// CPU settings for a directional light. Keep these out of the shader's Light::Data.
struct DirectionalShadowSettings {
    bool enabled{false};
    bool stabilize{true}; // Fit a rotation-invariant square and snap its center to the texel grid.
    uint8_t cascadeCount{1}; // 1 to 4 layers selected by linear camera depth.
    uint32_t resolution{2048};
    float maxDistance{30.0f}; // Positive camera-space depth in scene units.
    float depthBias{0.25f}; // Receiver offset in shadow texels.
    float slopeBias{1.0f}; // Multiplier of the caster's depth slope.
    bool biasEnabled{true}; // Bypass both offsets without losing the configured values.
    bool samplingEnabled{true}; // Allow generating the map without applying it to direct lighting.
    ShadowFilter filter{ShadowFilter::Hard};
    float splitLambda{0.5f}; // Perspective splits: 0 = uniform, 1 = logarithmic.
    float transitionFraction{0.1f}; // Fraction of each outgoing interval shared with the next map.
    bool blendEnabled{true}; // Disable interpolation without changing map coverage or caster selection.
};

/**
 * @brief     Class for Light
 */
class LUG_GRAPHICS_API Light : public Resource, public DirtyObject {
    friend class ::lug::Graphics::Builder::Light;

public:
    enum class Type: uint8_t {
        Ambient = 0,
        Directional = 1,
        Point = 2,
        Spot = 3
    };

    // No default values other than 0.0f, required fields will be filled by the function getData
    struct Data {
        Math::Vec3f position{0.0f, 0.0f, 0.0f};
        float distance{0.0f};
        Math::Vec4f color{0.0f, 0.0f, 0.0f, 0.0f};
        Math::Vec3f direction{0.0f, 0.0f, 0.0f};
        float constantAttenuation{0.0f};
        float linearAttenuation{0.0f};
        float quadraticAttenuation{0.0f};
        float falloffAngle{0.0f};
        float falloffExponent{0.0f};
        uint32_t type;
    };

public:
    Light(const Light&) = delete;
    Light(Light&&) = delete;

    Light& operator=(const Light&) = delete;
    Light& operator=(Light&&) = delete;

    ~Light() = default;

    /**
     * @brief      Sets the type.
     *
     * @param[in]  type  The type
     */
    void setType(Type type);
    /**
     * @brief      Sets the color.
     *
     * @param[in]  color  The color
     */
    void setColor(const Math::Vec4f& color);
    /**
     * @brief      Sets the direction.
     *
     * @param[in]  direction  The direction
     */
    void setDirection(const Math::Vec3f& direction);

    void setDirectionalShadowSettings(const DirectionalShadowSettings& settings);
    const DirectionalShadowSettings& getDirectionalShadowSettings() const;

    /**
     * @brief      Sets the constant attenuation.
     *
     * @param[in]  constantAttenuation  The constant attenuation
     */
    void setConstantAttenuation(float constantAttenuation);
    /// Point/spot radius in world units. Zero and positive infinity mean unlimited.
    /// Negative or NaN radii exclude the local light from the render scene.
    /// Ambient and directional lights ignore this setting.
    void setDistance(float distance);
    /**
     * @brief      Sets the linear attenuation.
     *
     * @param[in]  linearAttenuation  The linear attenuation
     */
    void setLinearAttenuation(float linearAttenuation);
    /**
     * @brief      Sets the quadratic attenuation.
     *
     * @param[in]  quadraticAttenuation  The quadratic attenuation
     */
    void setQuadraticAttenuation(float quadraticAttenuation);
    /**
     * @brief      Sets the falloff angle.
     *
     * @param[in]  falloffAngle  The falloff angle
     */
    void setFalloffAngle(float falloffAngle);
    /**
     * @brief      Sets the falloff exponent.
     *
     * @param[in]  falloffExponent  The falloff exponent
     */
    void setFalloffExponent(float falloffExponent);

    /**
     * @brief      Gets the light type.
     *
     * @return     The light type.
     */
    Type getType() const;

    /**
     * @brief      Gets the color.
     *
     * @return     The color.
     */
    const Math::Vec4f& getColor() const;
    /**
     * @brief      Gets the direction.
     *
     * @return     The direction.
     */
    const Math::Vec3f& getDirection() const;
    /**
     * @brief      Gets the constant attenuation.
     *
     * @return     The constant attenuation.
     */
    float getConstantAttenuation() const;
    /**
     * @brief      Gets the distance.
     *
     * @return     The distance.
     */
    float getDistance() const;
    /**
     * @brief      Gets the linear attenuation.
     *
     * @return     The linear attenuation.
     */
    float getLinearAttenuation() const;
    /**
     * @brief      Gets the quadratic attenuation.
     *
     * @return     The quadratic attenuation.
     */
    float getQuadraticAttenuation() const;
    /**
     * @brief      Gets the falloff angle.
     *
     * @return     The falloff angle.
     */
    float getFalloffAngle() const;
    /**
     * @brief      Gets the falloff exponent.
     *
     * @return     The falloff exponent.
     */
    float getFalloffExponent() const;

    /**
     * @brief      Gets the data.
     *
     * @param      lightData  The light data
     * @param      node       The node
     */
    void getData(Light::Data& lightData, const Scene::Node& node) const;

private:
    /**
     * @brief      Constructs a light
     *
     * @param[in]  name  The name of the light
     * @param[in]  type  The type of the Light
     */
    Light(const std::string& name, Type type);

protected:
    Type _type{Type::Ambient};
    DirectionalShadowSettings _directionalShadows;

    Math::Vec4f _color{0.0f, 0.0f, 0.0f, 1.0f};
    Math::Vec3f _direction{0.0f, 0.0f, 0.0f};
    float _constantAttenuation{0.0f};
    float _distance{0.0f};
    float _linearAttenuation{1.0f};
    float _quadraticAttenuation{1.0f};
    float _falloffAngle{Math::halfPi<float>()};
    float _falloffExponent{0.0f};
};

#include <lug/Graphics/Render/Light.inl>

} // Render
} // Graphics
} // lug
