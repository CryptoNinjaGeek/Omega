#include <utils/ObjectGenerator.h>
#include <render/Shader.h>
#include <render/CubeTexture.h>
#include <geometry/SkyBox.h>
#include <geometry/Object.h>

#include <glad/glad.h>
#include <GLFW/glfw3.h>

using namespace omega::utils;
using namespace omega::geometry;
using namespace omega::render;

auto ObjectGenerator::plane(input::ObjectGenerator input)
-> std::shared_ptr<omega::geometry::Object> {
  // set up vertex data (and buffer(s)) and configure vertex attributes
  // ------------------------------------------------------------------
  // Texture repeats every 2 world units by default (UV runs 0..size across
  // the 2*size plane); uvScale stretches or compresses that per axis.
  const float u = input.size * input.uvScale.x;
  const float v = input.size * input.uvScale.y;
  float vertices[] = {
	  // positions          // normals           // texture coords
	  -input.size, 0.f, -input.size, 0.0f, 1.0f, 0.0f, 0.0f, v, // Start
	  -input.size, 0.f, input.size, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f,
	  input.size, 0.f, input.size, 0.0f, 1.0f, 0.0f, u, 0.0f,
	  input.size, 0.f, input.size, 0.0f, 1.0f, 0.0f, u, 0.0f,
	  input.size, 0.f, -input.size, 0.0f, 1.0f, 0.0f, u, v,
	  -input.size, 0.f, -input.size, 0.0f, 1.0f, 0.0f, 0.0f, v};

  unsigned int VBO, cubeVAO;
  glGenVertexArrays(1, &cubeVAO);
  glGenBuffers(1, &VBO);

  glBindBuffer(GL_ARRAY_BUFFER, VBO);
  glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

  glBindVertexArray(cubeVAO);
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8*sizeof(float), (void *)0);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8*sizeof(float),
						(void *)(3*sizeof(float)));
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8*sizeof(float),
						(void *)(6*sizeof(float)));
  glEnableVertexAttribArray(2);

  auto object = std::make_shared<Object>(cubeVAO, VBO, 6);

  // Plane is flat on Y=0 and spans ±size on X and Z. The enclosing sphere
  // around a flat square has radius `size * sqrt(2)`. We deliberately keep
  // the sphere as-is rather than add a small Y fudge — the plane has zero
  // thickness and planar geometry matches planar bounds.
  object->setBoundingSphere(glm::vec3(0.0f),
                            input.size * 1.4142136f /* sqrt(2) */);

  object->setTextures(input.textures);
  object->setShader(input.shader);
  object->setName(input.name);

  if (input.position)
	object->position(input.position.value());
  if (input.matrix)
	object->setModel(input.matrix.value());
  if (input.material)
	object->setMaterial(input.material.value());
  if (input.lights)
	object->affectedByLights(input.lights.value());

  object->physics({
					  .bodyType = physics::BodyType::STATIC,
					  .colliderType = physics::ColliderType::PLANE,
					  .boundingBox = glm::vec3(input.size, 0.01f, input.size),
				  });

  return object;
}


