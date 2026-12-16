#pragma once

#include <fstream>
#include <iostream>
#include <string>
#include <unordered_map>

#include <system/Global.h>
#include <geometry/Matrix.h>
#include <geometry/Point2.h>
#include <geometry/Point3.h>
#include <geometry/Point4.h>

#include <interface/Light.h>

#include "glm/mat4x4.hpp"

namespace omega {
namespace render {
using namespace omega::geometry;

class OMEGA_EXPORT Shader {
private:
  unsigned int id{0};
  const int versionMajor;
  const int versionMinor;

  // Private functions
  std::string loadShaderSource(const std::string& fileName);
  unsigned int loadShaderFromFile(unsigned int type, const std::string& fileName);
  unsigned int loadShaderFromString(unsigned int type, const std::string& str_src);
  bool loadShadersFromString(const std::string& vertexCode, const std::string& fragmentCode,
							 const std::string& geometryCode = {});
  bool loadShadersFromFile(const std::string& vertexFile, const std::string& fragmentFile,
						   const std::string& geometryFile = {});

  void linkProgram(unsigned int vertexShader, unsigned int geometryShader,
				   unsigned int fragmentShader);

  // glGetUniformLocation parses the name on every call, which is costly
  // for names like "spotLight[0].position" set for every object every
  // frame. Locations are fixed once a program is linked, so cache them
  // (-1 for names the program doesn't use, too).
  int uniformLocation(const std::string& name);
  std::unordered_map<std::string, int> uniformLocations_;

public:
  Shader(const int versionMajor, const int versionMinor);

  Shader(const int versionMajor, const int versionMinor, const std::string& vertexFile,
		 const std::string& fragmentFile, const std::string& geometryFile = {});

  ~Shader();

  /**
   * True if the program is linked and ready for use. Shader::fromFile /
   * fromString always return a non-null shared_ptr for historical reasons,
   * so callers that need to detect a failed load (missing file, compile
   * error, link error) must check isValid() and not just the pointer.
   */
  bool isValid() const;

  /// Make this the current program. Draw calls use whatever program is
  /// current, so call this before drawing.
  void use();
  /// Bind program 0 (no program).
  void unuse();

  /// Uniform setters. Each one writes the uniform into *this* program and
  /// leaves the current program as it found it: `use(); setX(...); draw()`
  /// draws with this shader, and setting uniforms on another shader in
  /// between does not unbind it.
  void setInt(const std::string& name, int value);
  void setFloat(const std::string& name, float value);
  void setVec2(const std::string& name, glm::vec2 value);
  void setVec3(const std::string& name, glm::vec3 value);
  void setVec4(const std::string& name, glm::vec4 value);
  void setMat4fv(const std::string& name, glm::mat4 value, bool transpose = false);
  // A `uniform mat4 name[N]` array, from its first element.
  void setMat4Array(const std::string& name, const glm::mat4* values, int count);
  // Copies the current value of a float/int scalar or vector uniform from
  // `from` (e.g. a scene's ambient and fog onto a second shader that shares
  // its fragment stage). False if either program lacks it.
  bool copyUniform(Shader& from, const std::string& name);

  void setVec4(const std::string& name, float x, float y, float z, float w);
  void setVec3(const std::string& name, float x, float y, float z);

  void resetCounters() {
	point_lights_ = 0;
	spot_lights_ = 0;
	directional_lights_ = 0;
  }

  auto getLightNumber(interface::LightType) -> int;
  // Point-light slots in the core shader; objects take the nearest ones.
  static int maxPointLights();
  auto turnOffLights() -> void;

  static std::shared_ptr<Shader> fromString(const int versionMajor,
											const int versionMinor,
											const std::string& vertexCode,
											const std::string& fragmentCode,
											const std::string& geometryCode = {});

  static std::shared_ptr<Shader> fromFile(const int versionMajor,
										  const int versionMinor,
										  const std::string& vertexFile,
										  const std::string& fragmentFile,
										  const std::string& geometryFile = {});

private:
  unsigned int point_lights_{0};
  unsigned int spot_lights_{0};
  unsigned int directional_lights_{0};
};

}  // namespace render
}  // namespace omega
