#include <fstream>
#include <string>

#include <render/Shader.h>
#include <system/FileSystem.h>
#include <system/Log.h>

#if defined(WIN32)
#include "GL/glew.h"
#include "GL/wglew.h"
#include <GL\gl.h>
#include <GL\glu.h>
#else
#include <OpenGL/gl3.h>
#include <OpenGL/gl3ext.h>
#endif

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

using namespace omega::render;
using namespace omega::geometry;

#define MAX_POINT 8
#define MAX_SPOT 4
#define MAX_DIRECTIONAL 4

std::string Shader::loadShaderSource(const std::string& fileName) {
  std::string temp = "";
  std::string src = "";

  std::ifstream in_file;

  // Vertex
  in_file.open(fileName);

  if (in_file.is_open()) {
	while (std::getline(in_file, temp))
	  src += temp + "\n";
  } else {
	OMEGA_LOG_ERROR("shader", "Could not open file: {}", fileName);
  }

  in_file.close();
  return src;
}

GLuint Shader::loadShaderFromFile(GLenum type, const std::string& fileName) {
  char infoLog[512];
  GLint success;

  GLuint shader = glCreateShader(type);
  std::string str_src = fs::instance()->string(fileName);
  if (str_src.empty()) {
	OMEGA_LOG_ERROR("shader", "Could not open file: {}", fileName);
	return shader;
  }
  const GLchar *src = str_src.c_str();
  glShaderSource(shader, 1, &src, NULL);
  glCompileShader(shader);

  glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
  if (!success) {
	glGetShaderInfoLog(shader, 512, NULL, infoLog);
	OMEGA_LOG_ERROR("shader", "Compile failed for {}: {}", fileName, infoLog);
  }

  return shader;
}

GLuint Shader::loadShaderFromString(GLenum type, const std::string& str_src) {
  char infoLog[512];
  GLint success;

  GLuint shader = glCreateShader(type);
  const GLchar *src = str_src.c_str();
  glShaderSource(shader, 1, &src, NULL);
  glCompileShader(shader);

  glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
  if (!success) {
	glGetShaderInfoLog(shader, 512, NULL, infoLog);
	OMEGA_LOG_ERROR("shader",
					"Compile failed for inline source: {}\nsource:\n{}",
					infoLog, str_src);
  }

  return shader;
}

void Shader::linkProgram(GLuint vertexShader, GLuint geometryShader,
						 GLuint fragmentShader) {
  char infoLog[512];
  GLint success;

  this->id = glCreateProgram();
  uniformLocations_.clear();

  glAttachShader(this->id, vertexShader);

  if (geometryShader)
	glAttachShader(this->id, geometryShader);

  glAttachShader(this->id, fragmentShader);

  glLinkProgram(this->id);

  glGetProgramiv(this->id, GL_LINK_STATUS, &success);
  if (!success) {
	glGetProgramInfoLog(this->id, 512, NULL, infoLog);
	OMEGA_LOG_ERROR("shader", "Program link failed: {}", infoLog);
  }
}

// Constructors/Destructors
Shader::Shader(const int versionMajor, const int versionMinor,
			   const std::string& vertexFile, const std::string& fragmentFile,
			   const std::string& geometryFile)
	: versionMajor(versionMajor), versionMinor(versionMinor) {
  GLuint vertexShader = 0;
  GLuint geometryShader = 0;
  GLuint fragmentShader = 0;

  vertexShader = loadShaderFromFile(GL_VERTEX_SHADER, vertexFile);

  if (!geometryFile.empty())
	geometryShader = loadShaderFromFile(GL_GEOMETRY_SHADER, geometryFile);

  fragmentShader = loadShaderFromFile(GL_FRAGMENT_SHADER, fragmentFile);

  this->linkProgram(vertexShader, geometryShader, fragmentShader);

  // End
  glDeleteShader(vertexShader);
  glDeleteShader(geometryShader);
  glDeleteShader(fragmentShader);
}

Shader::Shader(const int versionMajor, const int versionMinor)
	: id(0), versionMajor(versionMajor), versionMinor(versionMinor) {
  // Empty constructor - shaders must be loaded separately via loadShadersFromFile/String
}

Shader::~Shader() { 
  if (id != 0) {
	glDeleteProgram(this->id);
  }
}

bool Shader::loadShadersFromString(const std::string& vertexCode,
								   const std::string& fragmentCode,
								   const std::string& geometryCode) {
  GLuint vertexShader = 0;
  GLuint geometryShader = 0;
  GLuint fragmentShader = 0;

  vertexShader = loadShaderFromString(GL_VERTEX_SHADER, vertexCode);

  if (!geometryCode.empty())
	geometryShader = loadShaderFromString(GL_GEOMETRY_SHADER, geometryCode);

  fragmentShader = loadShaderFromString(GL_FRAGMENT_SHADER, fragmentCode);

  this->linkProgram(vertexShader, geometryShader, fragmentShader);

  // End
  glDeleteShader(vertexShader);
  glDeleteShader(geometryShader);
  glDeleteShader(fragmentShader);
  return true;
}

bool Shader::loadShadersFromFile(const std::string& vertexFile,
								 const std::string& fragmentFile,
								 const std::string& geometryFile) {
  GLuint vertexShader = 0;
  GLuint geometryShader = 0;
  GLuint fragmentShader = 0;

  vertexShader = loadShaderFromFile(GL_VERTEX_SHADER, vertexFile);

  if (!geometryFile.empty())
	geometryShader = loadShaderFromFile(GL_GEOMETRY_SHADER, geometryFile);

  fragmentShader = loadShaderFromFile(GL_FRAGMENT_SHADER, fragmentFile);

  this->linkProgram(vertexShader, geometryShader, fragmentShader);

  // End
  glDeleteShader(vertexShader);
  glDeleteShader(geometryShader);
  glDeleteShader(fragmentShader);
  return true;
}

bool Shader::isValid() const {
  if (id == 0) return false;
  GLint linked = GL_FALSE;
  glGetProgramiv(id, GL_LINK_STATUS, &linked);
  return linked == GL_TRUE;
}

// Binding
void Shader::use() { glUseProgram(this->id); }

void Shader::unuse() { glUseProgram(0); }

// Uniform setters
//
// glUniform* writes to whichever program is current, so a setter has to bind
// this shader's program for the duration of the call. It must also put back
// whatever was bound before: callers routinely do `use(); setX(...); draw()`,
// and a setter that leaves a different program (or none) bound makes that
// draw fail silently with GL_INVALID_OPERATION.
//
// glProgramUniform* would avoid the bind altogether, but it is GL 4.1
// (ARB_separate_shader_objects) and Window asks for a 3.3 core context; macOS
// happens to hand out 4.1, other platforms need not. Save/restore works on
// any context the engine can create.
namespace {
class ProgramBinding {
public:
  explicit ProgramBinding(GLuint program) : program_(program) {
	glGetIntegerv(GL_CURRENT_PROGRAM, &previous_);
	if (static_cast<GLuint>(previous_) != program_)
	  glUseProgram(program_);
  }
  ~ProgramBinding() {
	if (static_cast<GLuint>(previous_) != program_)
	  glUseProgram(static_cast<GLuint>(previous_));
  }
  ProgramBinding(const ProgramBinding&) = delete;
  ProgramBinding& operator=(const ProgramBinding&) = delete;

private:
  GLuint program_;
  GLint previous_{0};
};
}  // namespace

int Shader::uniformLocation(const std::string& name) {
  auto it = uniformLocations_.find(name);
  if (it != uniformLocations_.end()) return it->second;
  const GLint location = glGetUniformLocation(this->id, name.c_str());
  uniformLocations_.emplace(name, location);
  return location;
}

void Shader::setInt(const std::string& name, GLint value) {
  ProgramBinding bind(this->id);
  glUniform1i(uniformLocation(name), value);
}

void Shader::setFloat(const std::string& name, GLfloat value) {
  ProgramBinding bind(this->id);
  glUniform1f(uniformLocation(name), value);
}

void Shader::setVec2(const std::string& name, glm::vec2 value) {
  ProgramBinding bind(this->id);
  glUniform2fv(uniformLocation(name), 1, &value[0]);
}

void Shader::setVec3(const std::string& name, glm::vec3 value) {
  ProgramBinding bind(this->id);
  glUniform3fv(uniformLocation(name), 1, &value[0]);
}

void Shader::setVec4(const std::string& name, glm::vec4 value) {
  ProgramBinding bind(this->id);
  glUniform4fv(uniformLocation(name), 1, &value[0]);
}

void Shader::setMat4fv(const std::string& name, glm::mat4 value,
					   bool transpose) {
  ProgramBinding bind(this->id);
  glUniformMatrix4fv(uniformLocation(name), 1, GL_FALSE,
					 &value[0][0]);
}

void Shader::setMat4Array(const std::string& name, const glm::mat4* values,
						  int count) {
  if (count <= 0) return;
  ProgramBinding bind(this->id);
  glUniformMatrix4fv(uniformLocation(name), count, GL_FALSE, &values[0][0][0]);
}

bool Shader::copyUniform(Shader& from, const std::string& name) {
  const GLint src = from.uniformLocation(name);
  const GLint dst = uniformLocation(name);
  if (src < 0 || dst < 0) return false;
  GLint count = 0;
  glGetProgramiv(from.id, GL_ACTIVE_UNIFORMS, &count);
  for (GLint i = 0; i < count; ++i) {
	char buffer[256];
	GLsizei length = 0;
	GLint size = 0;
	GLenum type = 0;
	glGetActiveUniform(from.id, static_cast<GLuint>(i), sizeof(buffer), &length,
					   &size, &type, buffer);
	if (name != std::string(buffer, length)) continue;
	GLfloat f[4] = {0, 0, 0, 0};
	GLint n[4] = {0, 0, 0, 0};
	ProgramBinding bind(this->id);
	switch (type) {
	  case GL_FLOAT: glGetUniformfv(from.id, src, f); glUniform1fv(dst, 1, f); return true;
	  case GL_FLOAT_VEC2: glGetUniformfv(from.id, src, f); glUniform2fv(dst, 1, f); return true;
	  case GL_FLOAT_VEC3: glGetUniformfv(from.id, src, f); glUniform3fv(dst, 1, f); return true;
	  case GL_FLOAT_VEC4: glGetUniformfv(from.id, src, f); glUniform4fv(dst, 1, f); return true;
	  case GL_INT:
	  case GL_BOOL:
	  case GL_SAMPLER_2D: glGetUniformiv(from.id, src, n); glUniform1iv(dst, 1, n); return true;
	  default: return false;
	}
  }
  return false;
}

void Shader::setVec3(const std::string& name, float x, float y, float z) {
  setVec3(name, glm::vec3(x, y, z));
}

void Shader::setVec4(const std::string& name, float x, float y, float z, float w) {
  setVec4(name, glm::vec4(x, y, z, w));
}

std::shared_ptr<Shader> Shader::fromString(const int versionMajor,
										   const int versionMinor,
										   const std::string& vertexCode,
										   const std::string& fragmentCode,
										   const std::string& geometryCode) {
  auto ptr = std::make_shared<Shader>(versionMajor, versionMinor);

  ptr->loadShadersFromString(vertexCode, fragmentCode, geometryCode);

  return ptr;
}

std::shared_ptr<Shader> Shader::fromFile(const int versionMajor,
										 const int versionMinor,
										 const std::string& vertexFile,
										 const std::string& fragmentFile,
										 const std::string& geometryFile) {
  auto ptr = std::make_shared<Shader>(versionMajor, versionMinor);

  ptr->loadShadersFromFile(vertexFile, fragmentFile, geometryFile);

  return ptr;
}

auto Shader::getLightNumber(interface::LightType type) -> int {
  switch (type) {
  case interface::LightType::POINT:
	if (point_lights_ >= MAX_POINT)
	  return -1;
	return point_lights_++;
  case interface::LightType::SPOT:
	if (spot_lights_ >= MAX_SPOT)
	  return -1;
	return spot_lights_++;
  case interface::LightType::DIRECTIONAL:
	if (directional_lights_ >= MAX_DIRECTIONAL)
	  return -1;
	return directional_lights_++;
  }
  return -1;
}

int Shader::maxPointLights() { return MAX_POINT; }

auto Shader::turnOffLights() -> void {
  for (int no = 0; no < MAX_SPOT; no++)
	setInt("spotLight[" + std::to_string(no) + "].on", 0);
  for (int no = 0; no < MAX_POINT; no++)
	setInt("pointLights[" + std::to_string(no) + "].on", 0);
  for (int no = 0; no < MAX_DIRECTIONAL; no++)
	setInt("dirLight[" + std::to_string(no) + "].on", 0);
}
