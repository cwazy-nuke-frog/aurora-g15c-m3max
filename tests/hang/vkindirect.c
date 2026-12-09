// vkindirect: one compute dispatch (direct or indirect) of a given shape; checks the
// invocation count and the largest global ID. A GPU hang shows as DEVICE_LOST.
//
// Usage: [VKI_SHADER=count|add|store] vkindirect direct|indirect GX GY GZ LX LY LZ
//   count (default): 4 same-address atomics per invocation; add: 1; store: no global
//   atomics, one slot per group holding the group's shared-memory thread count.
// Output: one line "<mode> g=GX,GY,GZ l=LX,LY,LZ -> OK|WRONG|LOST|TIMEOUT ..."; exit 0 only if OK.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

int main(int argc, char **argv) {
  if (argc != 8) {
    fprintf(stderr, "usage: %s direct|indirect GX GY GZ LX LY LZ\n", argv[0]);
    return 2;
  }
  int indirect = !strcmp(argv[1], "indirect");
  uint32_t g[3], l[3];
  for (int i = 0; i < 3; i++) {
    g[i] = (uint32_t)strtoul(argv[2 + i], NULL, 0);
    l[i] = (uint32_t)strtoul(argv[5 + i], NULL, 0);
  }

  VkApplicationInfo ai = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                          .apiVersion = VK_API_VERSION_1_2};
  VkInstanceCreateInfo ici = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                              .pApplicationInfo = &ai};
  VkInstance inst;
  CHECK(vkCreateInstance(&ici, NULL, &inst));
  uint32_t n = 1;
  VkResult er = vkEnumeratePhysicalDevices(inst, &n, &phys);
  if ((er != VK_SUCCESS && er != VK_INCOMPLETE) || n == 0) {
    fprintf(stderr, "no device\n");
    return 3;
  }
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
  make_buffer(16 + 4ull * 4200000, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &obuf, &omem, (void **)&out);
  make_buffer(256, VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT, &ibuf, &imem, (void **)&ind);
  ind[0] = g[0];
  ind[1] = g[1];
  ind[2] = g[2];
  if (getenv("VKI_GEOM")) {
    /* Six-word geometry block (global threads, then local size), for the
     * HK_G15_INDIRECT=local-nohelper experiment. */
    for (int i = 0; i < 3; i++) {
      ind[i] = g[i] * l[i];
      ind[3 + i] = l[i];
    }
  }

  const char *variant = getenv("VKI_SHADER") ? getenv("VKI_SHADER") : "count";
  const uint32_t *code = cs_count_spv;
  size_t code_size = sizeof(cs_count_spv);
  if (!strcmp(variant, "add")) {
    code = cs_add_spv;
    code_size = sizeof(cs_add_spv);
  } else if (!strcmp(variant, "store")) {
    code = cs_store_spv;
    code_size = sizeof(cs_store_spv);
  } else if (!strcmp(variant, "spin")) {
    code = cs_spin_spv;
    code_size = sizeof(cs_spin_spv);
  }
  uint64_t groups = (uint64_t)g[0] * g[1] * g[2];
  if (groups > 4200000) {
    fprintf(stderr, "too many groups\n");
    return 2;
  }
  VkShaderModuleCreateInfo smci = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                   .codeSize = code_size, .pCode = code};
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
  VkSpecializationMapEntry me[3] = {{0, 0, 4}, {1, 4, 4}, {2, 8, 4}};
  VkSpecializationInfo si = {.mapEntryCount = 3, .pMapEntries = me, .dataSize = 12, .pData = l};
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
  vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
  vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &ds, 0, NULL);
  if (getenv("VKI_LEAD_BARRIER")) {
    /* A barrier before any dispatch in the command buffer. */
    VkMemoryBarrier lb = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                          .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
                          .dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &lb, 0, NULL, 0, NULL);
    if (!strcmp(getenv("VKI_LEAD_BARRIER"), "fill")) {
      /* A transfer first, so there is real prior work. */
      vkCmdFillBuffer(cb, ibuf, 128, 64, 0);
      vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT,
                           VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &lb, 0, NULL, 0, NULL);
    }
  }
  int pre = getenv("VKI_PRE") != NULL;
  uint32_t pre_groups = 0, pre2_groups = 0;
  if (pre) {
    /* One ordinary group first, then a compute-to-indirect barrier. */
    pre_groups = getenv("VKI_PRE_GROUPS") ? (uint32_t)strtoul(getenv("VKI_PRE_GROUPS"), NULL, 0) : 1;
    vkCmdDispatch(cb, pre_groups, 1, 1);
    if (getenv("VKI_PRE2_GROUPS")) {
      /* A second dispatch before the barrier, with no barrier between. */
      pre2_groups = (uint32_t)strtoul(getenv("VKI_PRE2_GROUPS"), NULL, 0);
      vkCmdDispatch(cb, pre2_groups, 1, 1);
    }
    if (strcmp(getenv("VKI_PRE"), "nobarrier") != 0) {
    VkMemoryBarrier pb = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                          .srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT,
                          .dstAccessMask = VK_ACCESS_SHADER_READ_BIT |
                                           VK_ACCESS_SHADER_WRITE_BIT |
                                           VK_ACCESS_INDIRECT_COMMAND_READ_BIT};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT |
                             VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT,
                         0, 1, &pb, 0, NULL, 0, NULL);
    }
  }
  if (indirect)
    vkCmdDispatchIndirect(cb, ibuf, 0);
  else
    vkCmdDispatch(cb, g[0], g[1], g[2]);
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
  VkResult r = vkQueueSubmit(queue, 1, &sub, f);
  if (r == VK_SUCCESS)
    r = vkWaitForFences(dev, 1, &f, VK_TRUE, 5000000000ull);

  uint64_t want = (uint64_t)g[0] * g[1] * g[2] * l[0] * l[1] * l[2];
  if (pre)
    want += (uint64_t)(pre_groups + pre2_groups) * l[0] * l[1] * l[2];
  printf("%-5s %-8s g=%u,%u,%u l=%u,%u,%u -> ", variant, argv[1], g[0], g[1], g[2], l[0], l[1], l[2]);
  if (r == VK_ERROR_DEVICE_LOST) {
    printf("LOST\n");
    return 1;
  }
  if (r == VK_TIMEOUT) {
    printf("TIMEOUT\n");
    return 1;
  }
  if (r != VK_SUCCESS) {
    printf("ERROR %d\n", r);
    return 1;
  }
  if (strcmp(variant, "count") && strcmp(variant, "spin")) {  /* spin checks like count */
    int ok;
    if (!strcmp(variant, "add")) {
      ok = out[0] == want;
      printf("%s count=%u/%llu\n", ok ? "OK" : "WRONG", out[0], (unsigned long long)want);
    } else {
      uint64_t bad = 0;
      for (uint64_t i = 0; i < groups; i++)
        bad += out[4 + i] != l[0] * l[1] * l[2];
      ok = bad == 0;
      printf("%s groups=%llu bad=%llu\n", ok ? "OK" : "WRONG", (unsigned long long)groups,
             (unsigned long long)bad);
    }
    return ok ? 0 : 1;
  }
  uint32_t mx = g[0] * l[0] - 1, my = g[1] * l[1] - 1, mz = g[2] * l[2] - 1;
  int ok = want ? (out[0] == want && out[1] == mx && out[2] == my && out[3] == mz)
                : (out[0] == 0);
  printf("%s count=%u/%llu max=%u,%u,%u\n", ok ? "OK" : "WRONG", out[0],
         (unsigned long long)want, out[1], out[2], out[3]);
  vkDestroyDevice(dev, NULL);
  vkDestroyInstance(inst, NULL);
  return ok ? 0 : 1;
}
