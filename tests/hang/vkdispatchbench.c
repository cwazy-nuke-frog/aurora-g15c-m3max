// vkdispatchbench: launch overhead A/B. One command buffer holds N dispatches of G workgroups
// of L invocations (the 'add' shader: one atomic per invocation), optionally with a compute ->
// compute barrier between dispatches; it is submitted REPS times. Prints the median and the
// minimum wall time per submit (submit to fence), the same per dispatch, and GPU time from
// timestamps when the queue has them. Every rep's result is checked.
//
// Usage: vkdispatchbench direct|indirect N G L BARRIER(0|1) [REPS=15]
// Exit: 0 all reps correct; 1 a wrong count, a lost device or a timeout; 2 usage; 3 setup.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <vulkan/vulkan.h>

#include "vkindirect_spv.h"

#define CHECK(x)                                                               \
  do {                                                                         \
    VkResult r_ = (x);                                                         \
    if (r_ != VK_SUCCESS) {                                                    \
      fprintf(stderr, "%s failed: %d\n", #x, r_);                              \
      exit(3);                                                                 \
    }                                                                          \
  } while (0)

static VkDevice dev;
static VkPhysicalDevice phys;

static uint32_t find_mem(uint32_t bits, VkMemoryPropertyFlags want) {
  VkPhysicalDeviceMemoryProperties mp;
  vkGetPhysicalDeviceMemoryProperties(phys, &mp);
  for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
    if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want)
      return i;
  fprintf(stderr, "no memory type\n");
  exit(3);
}

static void make_buffer(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer *buf,
                        VkDeviceMemory *mem, void **map) {
  VkBufferCreateInfo bci = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                            .size = size, .usage = usage};
  CHECK(vkCreateBuffer(dev, &bci, NULL, buf));
  VkMemoryRequirements mr;
  vkGetBufferMemoryRequirements(dev, *buf, &mr);
  VkMemoryAllocateInfo mai = {
      .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size,
      .memoryTypeIndex = find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                         VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
  CHECK(vkAllocateMemory(dev, &mai, NULL, mem));
  CHECK(vkBindBufferMemory(dev, *buf, *mem, 0));
  CHECK(vkMapMemory(dev, *mem, 0, VK_WHOLE_SIZE, 0, map));
  memset(*map, 0, size);
}

static double now_ms(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

static int cmp_d(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return x < y ? -1 : x > y;
}

int main(int argc, char **argv) {
  if (argc != 6 && argc != 7) {
    fprintf(stderr, "usage: %s direct|indirect N G L BARRIER(0|1) [REPS]\n", argv[0]);
    return 2;
  }
  int indirect = !strcmp(argv[1], "indirect");
  uint32_t n = (uint32_t)strtoul(argv[2], NULL, 0), g = (uint32_t)strtoul(argv[3], NULL, 0);
  uint32_t l = (uint32_t)strtoul(argv[4], NULL, 0);
  int barrier = atoi(argv[5]), reps = argc == 7 ? atoi(argv[6]) : 15;
  if (!n || !g || !l || reps < 1 || reps > 1000) return 2;

  VkApplicationInfo ai = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                          .apiVersion = VK_API_VERSION_1_2};
  VkInstanceCreateInfo ici = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                              .pApplicationInfo = &ai};
  VkInstance inst;
  CHECK(vkCreateInstance(&ici, NULL, &inst));
  uint32_t nd = 1;
  VkResult er = vkEnumeratePhysicalDevices(inst, &nd, &phys);
  if ((er != VK_SUCCESS && er != VK_INCOMPLETE) || nd == 0) {
    fprintf(stderr, "no device\n");
    return 3;
  }
  VkPhysicalDeviceProperties props;
  vkGetPhysicalDeviceProperties(phys, &props);
  uint32_t nq = 1;
  VkQueueFamilyProperties qf;
  vkGetPhysicalDeviceQueueFamilyProperties(phys, &nq, &qf);
  int ts = qf.timestampValidBits > 0 && props.limits.timestampPeriod > 0;

  float prio = 1.0f;
  VkDeviceQueueCreateInfo qci = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
                                 .queueFamilyIndex = 0, .queueCount = 1,
                                 .pQueuePriorities = &prio};
  VkDeviceCreateInfo dci = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
                            .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci};
  CHECK(vkCreateDevice(phys, &dci, NULL, &dev));
  VkQueue queue;
  vkGetDeviceQueue(dev, 0, 0, &queue);

  VkBuffer obuf, ibuf;
  VkDeviceMemory omem, imem;
  uint32_t *out, *ind;
  make_buffer(256, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &obuf, &omem, (void **)&out);
  make_buffer(256, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT, &ibuf, &imem, (void **)&ind);
  ind[0] = g;
  ind[1] = 1;
  ind[2] = 1;

  VkShaderModuleCreateInfo smci = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                   .codeSize = sizeof(cs_add_spv), .pCode = cs_add_spv};
  VkShaderModule sm;
  CHECK(vkCreateShaderModule(dev, &smci, NULL, &sm));
  VkDescriptorSetLayoutBinding b = {.binding = 0,
                                    .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                                    .descriptorCount = 1,
                                    .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT};
  VkDescriptorSetLayoutCreateInfo dslci = {
      .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1,
      .pBindings = &b};
  VkDescriptorSetLayout dsl;
  CHECK(vkCreateDescriptorSetLayout(dev, &dslci, NULL, &dsl));
  VkPipelineLayoutCreateInfo plci = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                     .setLayoutCount = 1, .pSetLayouts = &dsl};
  VkPipelineLayout pl;
  CHECK(vkCreatePipelineLayout(dev, &plci, NULL, &pl));
  uint32_t lsz[3] = {l, 1, 1};
  VkSpecializationMapEntry me[3] = {{0, 0, 4}, {1, 4, 4}, {2, 8, 4}};
  VkSpecializationInfo si = {.mapEntryCount = 3, .pMapEntries = me, .dataSize = 12, .pData = lsz};
  VkComputePipelineCreateInfo cpci = {
      .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
      .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = sm, .pName = "main",
                .pSpecializationInfo = &si},
      .layout = pl};
  VkPipeline pipe;
  CHECK(vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpci, NULL, &pipe));

  VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1};
  VkDescriptorPoolCreateInfo dpci = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                     .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &ps};
  VkDescriptorPool dp;
  CHECK(vkCreateDescriptorPool(dev, &dpci, NULL, &dp));
  VkDescriptorSetAllocateInfo dsai = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                      .descriptorPool = dp, .descriptorSetCount = 1,
                                      .pSetLayouts = &dsl};
  VkDescriptorSet ds;
  CHECK(vkAllocateDescriptorSets(dev, &dsai, &ds));
  VkDescriptorBufferInfo dbi = {obuf, 0, VK_WHOLE_SIZE};
  VkWriteDescriptorSet w = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = ds,
                            .descriptorCount = 1,
                            .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                            .pBufferInfo = &dbi};
  vkUpdateDescriptorSets(dev, 1, &w, 0, NULL);

  VkQueryPool qp = VK_NULL_HANDLE;
  if (ts) {
    VkQueryPoolCreateInfo qpci = {.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
                                  .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = 2};
    if (vkCreateQueryPool(dev, &qpci, NULL, &qp) != VK_SUCCESS) ts = 0;
  }

  VkCommandPoolCreateInfo cpi = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                 .queueFamilyIndex = 0};
  VkCommandPool cp;
  CHECK(vkCreateCommandPool(dev, &cpi, NULL, &cp));
  VkCommandBufferAllocateInfo cbai = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                      .commandPool = cp,
                                      .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
                                      .commandBufferCount = 1};
  VkCommandBuffer cb;
  CHECK(vkAllocateCommandBuffers(dev, &cbai, &cb));
  VkCommandBufferBeginInfo bi = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  CHECK(vkBeginCommandBuffer(cb, &bi));
  if (ts) {
    vkCmdResetQueryPool(cb, qp, 0, 2);
    vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, qp, 0);
  }
  vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
  vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, NULL);
  VkMemoryBarrier cb2cb = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                           .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
                           .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT};
  for (uint32_t i = 0; i < n; i++) {
    if (barrier && i)
      vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                           VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &cb2cb, 0, NULL, 0, NULL);
    if (indirect)
      vkCmdDispatchIndirect(cb, ibuf, 0);
    else
      vkCmdDispatch(cb, g, 1, 1);
  }
  if (ts) vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, qp, 1);
  VkMemoryBarrier mb = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                        .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
                        .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
  vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0,
                       1, &mb, 0, NULL, 0, NULL);
  CHECK(vkEndCommandBuffer(cb));

  VkFenceCreateInfo fci = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  VkFence f;
  CHECK(vkCreateFence(dev, &fci, NULL, &f));
  VkSubmitInfo sub = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1,
                      .pCommandBuffers = &cb};
  uint64_t want = (uint64_t)n * g * l;
  double *wall = calloc(reps, sizeof(double)), *gpu = calloc(reps, sizeof(double));
  int gpu_n = 0;
  for (int rep = 0; rep < reps; rep++) {
    out[0] = 0;
    double t0 = now_ms();
    VkResult r = vkQueueSubmit(queue, 1, &sub, f);
    if (r == VK_SUCCESS) r = vkWaitForFences(dev, 1, &f, VK_TRUE, 10000000000ull);
    double t1 = now_ms();
    if (r != VK_SUCCESS) {
      printf("%s n=%u g=%u l=%u barrier=%d -> %s (rep %d)\n", argv[1], n, g, l, barrier,
             r == VK_ERROR_DEVICE_LOST ? "LOST" : r == VK_TIMEOUT ? "TIMEOUT" : "ERROR", rep);
      return 1;
    }
    if (out[0] != want) {
      printf("%s n=%u g=%u l=%u barrier=%d -> WRONG count=%u/%llu (rep %d)\n", argv[1], n, g, l,
             barrier, out[0], (unsigned long long)want, rep);
      return 1;
    }
    wall[rep] = t1 - t0;
    uint64_t q[2];
    if (ts && vkGetQueryPoolResults(dev, qp, 0, 2, sizeof(q), q, 8,
                                    VK_QUERY_RESULT_64_BIT) == VK_SUCCESS && q[1] > q[0])
      gpu[gpu_n++] = (double)(q[1] - q[0]) * props.limits.timestampPeriod / 1e6;
    CHECK(vkResetFences(dev, 1, &f));
  }
  qsort(wall, reps, sizeof(double), cmp_d);
  double med = wall[reps / 2];
  printf("%-8s n=%-5u g=%-4u l=%-4u barrier=%d: wall median %8.3f ms (min %8.3f) = %7.3f us/dispatch",
         argv[1], n, g, l, barrier, med, wall[0], med * 1e3 / n);
  if (gpu_n) {
    qsort(gpu, gpu_n, sizeof(double), cmp_d);
    printf("  gpu median %8.3f ms = %7.3f us/dispatch", gpu[gpu_n / 2], gpu[gpu_n / 2] * 1e3 / n);
  }
  printf("  OK\n");
  vkDestroyDevice(dev, NULL);
  vkDestroyInstance(inst, NULL);
  return 0;
}
