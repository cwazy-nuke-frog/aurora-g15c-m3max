// vksoftfault-gfx: soft faults in vertex and fragment shaders. A 16x16 R32_UINT render with
// dynamic rendering; the shaders access a raw GPU address through a buffer-device-address
// pointer.
//   vksoftfault-gfx ctl         fragment shader on a real buffer holding 0x12345678
//   vksoftfault-gfx frag [A]    fragment shaders read A (default 0x2f000000000, never mapped)
//   vksoftfault-gfx vert [A]    the vertex shader reads A
//   vksoftfault-gfx fragw [A]   one fragment writes 0xdeadbeef to A, every fragment reads A
// Prints the fence result and the distinct pixel values.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#include "sfg_spv.h"

#define CHECK(x)                                                               \
  do {                                                                         \
    VkResult r_ = (x);                                                         \
    if (r_ != VK_SUCCESS) {                                                    \
      fprintf(stderr, "%s failed: %d\n", #x, r_);                              \
      exit(3);                                                                 \
    }                                                                          \
  } while (0)
#define W 16

static VkDevice dev;
static VkPhysicalDevice phys;

static uint32_t find_mem(uint32_t bits, VkMemoryPropertyFlags want) {
  VkPhysicalDeviceMemoryProperties mp;
  vkGetPhysicalDeviceMemoryProperties(phys, &mp);
  for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
    if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) return i;
  fprintf(stderr, "no memory type\n");
  exit(3);
}

static VkDeviceMemory alloc_for(VkMemoryRequirements mr, VkMemoryPropertyFlags want, int bda) {
  VkMemoryAllocateFlagsInfo afi = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO,
                                   .flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT};
  VkMemoryAllocateInfo mai = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                              .pNext = bda ? &afi : NULL, .allocationSize = mr.size,
                              .memoryTypeIndex = find_mem(mr.memoryTypeBits, want)};
  VkDeviceMemory m;
  CHECK(vkAllocateMemory(dev, &mai, NULL, &m));
  return m;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: %s ctl|frag|vert|fragw [ADDR]\n", argv[0]);
    return 2;
  }
  const char *m = argv[1];
  uint32_t mode = !strcmp(m, "vert") ? 1 : !strcmp(m, "fragw") ? 2 : 0;
  int ctl = !strcmp(m, "ctl");
  uint64_t addr = argc > 2 ? strtoull(argv[2], NULL, 0) : 0x2f000000000ull;

  VkApplicationInfo ai = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                          .apiVersion = VK_API_VERSION_1_3};
  VkInstanceCreateInfo ici = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                              .pApplicationInfo = &ai};
  VkInstance inst;
  CHECK(vkCreateInstance(&ici, NULL, &inst));
  uint32_t n = 1;
  VkResult er = vkEnumeratePhysicalDevices(inst, &n, &phys);
  if ((er != VK_SUCCESS && er != VK_INCOMPLETE) || n == 0) return 3;
  VkPhysicalDeviceVulkan13Features f13 = {
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .dynamicRendering = VK_TRUE};
  VkPhysicalDeviceVulkan12Features f12 = {
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &f13,
      .bufferDeviceAddress = VK_TRUE};
  VkPhysicalDeviceFeatures2 f2 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
                                  .pNext = &f12};
  f2.features.vertexPipelineStoresAndAtomics = VK_TRUE;
  f2.features.fragmentStoresAndAtomics = VK_TRUE;
  float prio = 1.0f;
  VkDeviceQueueCreateInfo qci = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
                                 .queueFamilyIndex = 0, .queueCount = 1, .pQueuePriorities = &prio};
  VkDeviceCreateInfo dci = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &f2,
                            .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci};
  CHECK(vkCreateDevice(phys, &dci, NULL, &dev));
  VkQueue queue;
  vkGetDeviceQueue(dev, 0, 0, &queue);
  VkMemoryPropertyFlags host =
      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

  /* Control target buffer and readback buffer. */
  VkBufferCreateInfo tbci = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = 4096,
                             .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                      VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT};
  VkBuffer tbuf;
  CHECK(vkCreateBuffer(dev, &tbci, NULL, &tbuf));
  VkMemoryRequirements mr;
  vkGetBufferMemoryRequirements(dev, tbuf, &mr);
  VkDeviceMemory tmem = alloc_for(mr, host, 1);
  CHECK(vkBindBufferMemory(dev, tbuf, tmem, 0));
  uint32_t *tgt;
  CHECK(vkMapMemory(dev, tmem, 0, VK_WHOLE_SIZE, 0, (void **)&tgt));
  for (int i = 0; i < 1024; i++) tgt[i] = 0x12345678u;
  if (ctl) {
    VkBufferDeviceAddressInfo bai = {.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO,
                                     .buffer = tbuf};
    addr = vkGetBufferDeviceAddress(dev, &bai);
  }
  VkBufferCreateInfo rbci = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = W * W * 4,
                             .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT};
  VkBuffer rbuf;
  CHECK(vkCreateBuffer(dev, &rbci, NULL, &rbuf));
  vkGetBufferMemoryRequirements(dev, rbuf, &mr);
  VkDeviceMemory rmem = alloc_for(mr, host, 0);
  CHECK(vkBindBufferMemory(dev, rbuf, rmem, 0));
  uint32_t *px;
  CHECK(vkMapMemory(dev, rmem, 0, VK_WHOLE_SIZE, 0, (void **)&px));
  memset(px, 0xa5, W * W * 4);

  /* Color target. */
  VkImageCreateInfo imci = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                            .imageType = VK_IMAGE_TYPE_2D, .format = VK_FORMAT_R32_UINT,
                            .extent = {W, W, 1}, .mipLevels = 1, .arrayLayers = 1,
                            .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
                            .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                     VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
  VkImage img;
  CHECK(vkCreateImage(dev, &imci, NULL, &img));
  vkGetImageMemoryRequirements(dev, img, &mr);
  VkDeviceMemory imem = alloc_for(mr, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
  CHECK(vkBindImageMemory(dev, img, imem, 0));
  VkImageViewCreateInfo ivci = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img,
                                .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_R32_UINT,
                                .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
  VkImageView iv;
  CHECK(vkCreateImageView(dev, &ivci, NULL, &iv));

  /* Pipeline. */
  VkShaderModule vs, fs;
  VkShaderModuleCreateInfo smci = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                   .codeSize = sizeof(sfg_vert_spv), .pCode = sfg_vert_spv};
  CHECK(vkCreateShaderModule(dev, &smci, NULL, &vs));
  smci.codeSize = sizeof(sfg_frag_spv);
  smci.pCode = sfg_frag_spv;
  CHECK(vkCreateShaderModule(dev, &smci, NULL, &fs));
  VkPushConstantRange pcr = {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 12};
  VkPipelineLayoutCreateInfo plci = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                     .pushConstantRangeCount = 1, .pPushConstantRanges = &pcr};
  VkPipelineLayout pl;
  CHECK(vkCreatePipelineLayout(dev, &plci, NULL, &pl));
  VkPipelineShaderStageCreateInfo st[2] = {
      {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
       .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vs, .pName = "main"},
      {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
       .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fs, .pName = "main"}};
  VkPipelineVertexInputStateCreateInfo vi = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  VkPipelineInputAssemblyStateCreateInfo ia = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
      .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
  VkViewport vp = {0, 0, W, W, 0, 1};
  VkRect2D sc = {{0, 0}, {W, W}};
  VkPipelineViewportStateCreateInfo vps = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1,
      .pViewports = &vp, .scissorCount = 1, .pScissors = &sc};
  VkPipelineRasterizationStateCreateInfo rs = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
      .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1};
  VkPipelineMultisampleStateCreateInfo ms = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
      .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
  VkPipelineColorBlendAttachmentState cba = {.colorWriteMask = 0xf};
  VkPipelineColorBlendStateCreateInfo cb = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1,
      .pAttachments = &cba};
  VkFormat fmt = VK_FORMAT_R32_UINT;
  VkPipelineRenderingCreateInfo prci = {.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
                                        .colorAttachmentCount = 1,
                                        .pColorAttachmentFormats = &fmt};
  VkGraphicsPipelineCreateInfo gpci = {
      .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &prci, .stageCount = 2,
      .pStages = st, .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vps,
      .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &cb, .layout = pl};
  VkPipeline pipe;
  CHECK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gpci, NULL, &pipe));

  /* Record. */
  VkCommandPoolCreateInfo cpi = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                 .queueFamilyIndex = 0};
  VkCommandPool cp;
  CHECK(vkCreateCommandPool(dev, &cpi, NULL, &cp));
  VkCommandBufferAllocateInfo cbai = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                      .commandPool = cp, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
                                      .commandBufferCount = 1};
  VkCommandBuffer c;
  CHECK(vkAllocateCommandBuffers(dev, &cbai, &c));
  VkCommandBufferBeginInfo bi = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  CHECK(vkBeginCommandBuffer(c, &bi));
  VkImageMemoryBarrier toc = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                              .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                              .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                              .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .image = img,
                              .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
  vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                       VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, NULL, 0, NULL, 1, &toc);
  VkRenderingAttachmentInfo att = {.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
                                   .imageView = iv,
                                   .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                   .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                                   .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
                                   .clearValue.color.uint32 = {0xcccccccc}};
  VkRenderingInfo ri = {.sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = {{0, 0}, {W, W}},
                        .layerCount = 1, .colorAttachmentCount = 1, .pColorAttachments = &att};
  vkCmdBeginRendering(c, &ri);
  vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
  uint32_t pc[3] = {(uint32_t)addr, (uint32_t)(addr >> 32), mode};
  vkCmdPushConstants(c, pl, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                     sizeof(pc), pc);
  vkCmdDraw(c, 3, 1, 0, 0);
  vkCmdEndRendering(c);
  VkImageMemoryBarrier tot = toc;
  tot.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  tot.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  tot.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  tot.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &tot);
  VkBufferImageCopy bic = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                           .imageExtent = {W, W, 1}};
  vkCmdCopyImageToBuffer(c, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rbuf, 1, &bic);
  VkMemoryBarrier mb = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
                        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                        .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
  vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0,
                       NULL, 0, NULL);
  CHECK(vkEndCommandBuffer(c));
  VkFenceCreateInfo fci = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  VkFence f;
  CHECK(vkCreateFence(dev, &fci, NULL, &f));
  VkSubmitInfo sub = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1,
                      .pCommandBuffers = &c};
  VkResult r = vkQueueSubmit(queue, 1, &sub, f);
  if (r == VK_SUCCESS) r = vkWaitForFences(dev, 1, &f, VK_TRUE, 5000000000ull);
  printf("%-5s addr=0x%llx -> ", m, (unsigned long long)addr);
  if (r != VK_SUCCESS) {
    printf("%s\n", r == VK_ERROR_DEVICE_LOST ? "LOST" : r == VK_TIMEOUT ? "TIMEOUT" : "ERROR");
    return 1;
  }
  /* Distinct pixel values with counts. */
  uint32_t vals[8], cnt[8], nv = 0;
  for (int i = 0; i < W * W; i++) {
    uint32_t j = 0;
    while (j < nv && vals[j] != px[i]) j++;
    if (j == nv && nv < 8) { vals[nv] = px[i]; cnt[nv++] = 0; }
    if (j < nv) cnt[j]++;
  }
  printf("ok, pixels:");
  for (uint32_t j = 0; j < nv; j++) printf(" %08x x%u", vals[j], cnt[j]);
  printf("\n");
  vkDestroyDevice(dev, NULL);
  vkDestroyInstance(inst, NULL);
  return 0;
}
