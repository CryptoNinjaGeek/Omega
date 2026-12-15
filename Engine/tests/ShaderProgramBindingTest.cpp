// ShaderProgramBindingTest — the Shader uniform setters must leave the
// current GL program exactly as they found it.
//
// They used to bind their own program and then bind program 0, so the
// common pattern `shader->use(); shader->setMat4fv(...); glDraw*()` drew with
// no program and GL dropped the draw (GL_INVALID_OPERATION). That left every
// stencil-mode portal empty until the call site was patched.
//
// These tests need a real OpenGL context. They open a hidden GLFW window and
// skip when there is no display or no 3.3 core context to be had.

#include <gtest/gtest.h>

#include <glad/glad.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <render/Shader.h>

#include <glm/glm.hpp>

#include <memory>

using omega::render::Shader;

namespace {

// Every uniform type the setters cover, all of them live (the shader uses
// each one) so they keep a location after linking.
const char* kVertex = R"(#version 330 core
uniform mat4 model;
uniform vec4 tint;
uniform vec3 offset;
uniform vec2 scale;
uniform float weight;
uniform int mode;
out vec4 color;
void main() {
  gl_Position = model * vec4(offset * weight, 1.0) + vec4(scale, 0.0, 0.0);
  color = tint * float(mode);
  gl_PointSize = 1.0;
}
)";

const char* kFragment = R"(#version 330 core
in vec4 color;
out vec4 FragColor;
void main() { FragColor = color; }
)";

GLuint currentProgram() {
  GLint program = 0;
  glGetIntegerv(GL_CURRENT_PROGRAM, &program);
  return static_cast<GLuint>(program);
}

// Shader keeps its program id private; the way to learn it is to bind it.
GLuint programOf(Shader& shader) {
  const GLuint previous = currentProgram();
  shader.use();
  const GLuint id = currentProgram();
  glUseProgram(previous);
  return id;
}

// Runs every setter once.
void setAll(Shader& shader) {
  shader.setMat4fv("model", glm::mat4(1.0f));
  shader.setVec4("tint", glm::vec4(1.0f, 0.5f, 0.25f, 1.0f));
  shader.setVec4("tint", 1.0f, 0.5f, 0.25f, 1.0f);
  shader.setVec3("offset", glm::vec3(0.0f));
  shader.setVec3("offset", 0.0f, 0.0f, 0.0f);
  shader.setVec2("scale", glm::vec2(0.0f));
  shader.setFloat("weight", 1.0f);
  shader.setInt("mode", 1);
}

class ShaderProgramBindingTest : public ::testing::Test {
protected:
  void SetUp() override {
    if (!glfwInit()) GTEST_SKIP() << "GLFW could not initialise (no display?)";
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    window_ = glfwCreateWindow(64, 64, "ShaderProgramBindingTest", nullptr,
                               nullptr);
    if (!window_) {
      glfwTerminate();
      GTEST_SKIP() << "No OpenGL 3.3 core context available";
    }
    glfwMakeContextCurrent(window_);
    ASSERT_TRUE(gladLoadGLLoader(
        reinterpret_cast<GLADloadproc>(glfwGetProcAddress)));

    a_ = Shader::fromString(3, 3, kVertex, kFragment);
    b_ = Shader::fromString(3, 3, kVertex, kFragment);
    ASSERT_TRUE(a_->isValid());
    ASSERT_TRUE(b_->isValid());
    aId_ = programOf(*a_);
    bId_ = programOf(*b_);
    ASSERT_NE(aId_, 0u);
    ASSERT_NE(bId_, 0u);
    ASSERT_NE(aId_, bId_);
    glUseProgram(0);
    while (glGetError() != GL_NO_ERROR) {
    }
  }

  void TearDown() override {
    // Programs must go while the context is still alive.
    a_.reset();
    b_.reset();
    if (window_) {
      glfwDestroyWindow(window_);
      glfwTerminate();
    }
  }

  GLFWwindow* window_{nullptr};
  std::shared_ptr<Shader> a_;
  std::shared_ptr<Shader> b_;
  GLuint aId_{0};
  GLuint bId_{0};
};

}  // namespace

TEST_F(ShaderProgramBindingTest, SettersKeepOwnProgramBoundAfterUse) {
  a_->use();
  setAll(*a_);
  EXPECT_EQ(currentProgram(), aId_);
}

TEST_F(ShaderProgramBindingTest, SettersOnAnotherShaderKeepCurrentProgram) {
  a_->use();
  setAll(*b_);
  EXPECT_EQ(currentProgram(), aId_);
}

TEST_F(ShaderProgramBindingTest, SettersWithNoProgramBoundLeaveNoneBound) {
  glUseProgram(0);
  setAll(*a_);
  EXPECT_EQ(currentProgram(), 0u);
}

TEST_F(ShaderProgramBindingTest, SettersWriteIntoTheirOwnProgram) {
  // Set on b while a is bound: the value must land in b, not in a.
  a_->use();
  a_->setFloat("weight", 1.0f);
  b_->setFloat("weight", 0.25f);
  b_->setInt("mode", 7);

  GLfloat aWeight = 0.0f, bWeight = 0.0f;
  GLint bMode = 0;
  glGetUniformfv(aId_, glGetUniformLocation(aId_, "weight"), &aWeight);
  glGetUniformfv(bId_, glGetUniformLocation(bId_, "weight"), &bWeight);
  glGetUniformiv(bId_, glGetUniformLocation(bId_, "mode"), &bMode);
  EXPECT_FLOAT_EQ(aWeight, 1.0f);
  EXPECT_FLOAT_EQ(bWeight, 0.25f);
  EXPECT_EQ(bMode, 7);
  EXPECT_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR));
}

TEST_F(ShaderProgramBindingTest, UseThenSetThenDrawIsAcceptedByGL) {
  // The exact call order that dropped the stencil portal draws.
  GLuint vao = 0;
  glGenVertexArrays(1, &vao);
  glBindVertexArray(vao);

  a_->use();
  setAll(*a_);
  glDrawArrays(GL_POINTS, 0, 1);
  EXPECT_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR));

  glBindVertexArray(0);
  glDeleteVertexArrays(1, &vao);
}

TEST_F(ShaderProgramBindingTest, CreatingAShaderKeepsCurrentProgram) {
  // Linking used to finish with glUseProgram(0) too.
  a_->use();
  auto c = Shader::fromString(3, 3, kVertex, kFragment);
  EXPECT_TRUE(c->isValid());
  EXPECT_EQ(currentProgram(), aId_);
}
