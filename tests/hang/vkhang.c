// vkhang <mode>: headless Vulkan (hk) GPU hang test, the Vulkan counterpart of hang.c.
//   ok           one normal render, read back: the GPU works
//   okloop       normal renders for ~4 s in one device: an innocent bystander
//   frag         full-screen draw whose fragment shader never ends
//   grow-queued  heavy render (fits the initial PB), frag hang, then 4 renders of GROW_TRIS
//                (env, default 512) full-screen triangles on a GROW_SIZE^2 (env, default
//                4096) target, each its own vkQueueSubmit: renders needing PB growth
//                published behind the hung one (the 11-23 shape, through hk)
// Prints what an app sees: the fence wait result for the hang, then the result of one more
// submit (a game's next frame). Exit: 0 ok passed or the hang was reported
// (VK_ERROR_DEVICE_LOST); 1 ok read wrong pixels; 3 the hang returned with nothing reported;
// 2 setup failed.
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "vkhang_spv.h"

#define CHECK(x)                                                                     \
  do {                                                                               \
    VkResult r_ = (x);                                                               \
    if (r_ != VK_SUCCESS) {                                                          \
      fprintf(stderr, "%s:%d %s = %d\n", __FILE__, __LINE__, #x, r_);                \
      exit(2);                                                                       \
    }                                                                                \
  } while (0)

static VkDevice dev;
static VkPhysicalDevice phys;
static VkQueue queue;
static VkCommandPool pool;
static VkPhysicalDeviceMemoryProperties memprops;

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

static uint32_t memtype(uint32_t bits, VkMemoryPropertyFlags want) {
  for (uint32_t i = 0; i < memprops.memoryTypeCount; i++)
    if ((bits & (1u << i)) && (memprops.memoryTypes[i].propertyFlags & want) == want) return i;
  fprintf(stderr, "no memory type\n");
  exit(2);
}

struct target {
  VkImage img;
  VkImageView view;
  uint32_t size;
};

static struct target make_target(uint32_t size) {
  struct target t = {.size = size};
  VkImageCreateInfo ici = {
      .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
      .imageType = VK_IMAGE_TYPE_2D,
      .format = VK_FORMAT_R8G8B8A8_UNORM,
      .extent = {size, size, 1},
      .mipLevels = 1,
      .arrayLayers = 1,
      .samples = VK_SAMPLE_COUNT_1_BIT,
      .tiling = VK_IMAGE_TILING_OPTIMAL,
      .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
  };
  CHECK(vkCreateImage(dev, &ici, NULL, &t.img));
  VkMemoryRequirements mr;
  vkGetImageMemoryRequirements(dev, t.img, &mr);
  VkMemoryAllocateInfo mai = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                              .allocationSize = mr.size,
                              .memoryTypeIndex = memtype(mr.memoryTypeBits,
                                                         VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
  VkDeviceMemory mem;
  CHECK(vkAllocateMemory(dev, &mai, NULL, &mem));
  CHECK(vkBindImageMemory(dev, t.img, mem, 0));
  VkImageViewCreateInfo vci = {
      .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
      .image = t.img,
      .viewType = VK_IMAGE_VIEW_TYPE_2D,
      .format = VK_FORMAT_R8G8B8A8_UNORM,
      .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
  };
  CHECK(vkCreateImageView(dev, &vci, NULL, &t.view));
  return t;
}

static VkShaderModule module(const uint32_t *code, size_t bytes) {
  VkShaderModuleCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                 .codeSize = bytes,
                                 .pCode = code};
  VkShaderModule m;
  CHECK(vkCreateShaderModule(dev, &ci, NULL, &m));
  return m;
}

static VkPipelineLayout layout;

static VkPipeline pipeline(VkShaderModule vs, VkShaderModule fs) {
  VkPipelineShaderStageCreateInfo st[2] = {
      {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
       .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vs, .pName = "main"},
      {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
       .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fs, .pName = "main"},
  };
  VkPipelineVertexInputStateCreateInfo vi = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  VkPipelineInputAssemblyStateCreateInfo ia = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
      .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
  VkPipelineViewportStateCreateInfo vp = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
      .viewportCount = 1, .scissorCount = 1};
  VkPipelineRasterizationStateCreateInfo rs = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
      .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1};
  VkPipelineMultisampleStateCreateInfo ms = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
      .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
  VkPipelineColorBlendAttachmentState cba = {.colorWriteMask = 0xf};
  VkPipelineColorBlendStateCreateInfo cb = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
      .attachmentCount = 1, .pAttachments = &cba};
  VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo ds = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
      .dynamicStateCount = 2, .pDynamicStates = dyn};
  VkFormat fmt = VK_FORMAT_R8G8B8A8_UNORM;
  VkPipelineRenderingCreateInfo ri = {.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
                                      .colorAttachmentCount = 1,
                                      .pColorAttachmentFormats = &fmt};
  VkGraphicsPipelineCreateInfo pci = {
      .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
      .pNext = &ri, .stageCount = 2, .pStages = st, .pVertexInputState = &vi,
      .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs,
      .pMultisampleState = &ms, .pColorBlendState = &cb, .pDynamicState = &ds,
      .layout = layout};
  VkPipeline p;
  CHECK(vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &pci, NULL, &p));
  return p;
}

// One render of `vertices` with `p` into `t`, cleared first; optionally copied to `readback`.
static VkCommandBuffer record(VkPipeline p, struct target *t, uint32_t vertices,
                              VkBuffer readback) {
  VkCommandBufferAllocateInfo ai = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                    .commandPool = pool,
                                    .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
                                    .commandBufferCount = 1};
  VkCommandBuffer cmd;
  CHECK(vkAllocateCommandBuffers(dev, &ai, &cmd));
  VkCommandBufferBeginInfo bi = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  CHECK(vkBeginCommandBuffer(cmd, &bi));
  VkImageMemoryBarrier b = {
      .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
      .dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
      .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
      .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
      .image = t->img,
      .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                       VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, NULL, 0, NULL, 1, &b);
  VkRenderingAttachmentInfo ca = {.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
                                  .imageView = t->view,
                                  .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                  .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                                  .storeOp = VK_ATTACHMENT_STORE_OP_STORE};
  VkRenderingInfo rinfo = {.sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
                           .renderArea = {{0, 0}, {t->size, t->size}},
                           .layerCount = 1,
                           .colorAttachmentCount = 1,
                           .pColorAttachments = &ca};
  vkCmdBeginRendering(cmd, &rinfo);
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
  VkViewport vp = {0, 0, (float)t->size, (float)t->size, 0, 1};
  VkRect2D sc = {{0, 0}, {t->size, t->size}};
  vkCmdSetViewport(cmd, 0, 1, &vp);
  vkCmdSetScissor(cmd, 0, 1, &sc);
  int32_t u = 0;  // 0 at run time: the hang loop can't be proven finite
  vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4, &u);
  vkCmdDraw(cmd, vertices, 1, 0, 0);
  vkCmdEndRendering(cmd);
  if (readback) {
    b.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    b.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
    VkBufferImageCopy c = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                           .imageOffset = {(int32_t)t->size / 2, (int32_t)t->size / 2, 0},
                           .imageExtent = {1, 1, 1}};
    vkCmdCopyImageToBuffer(cmd, t->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback, 1, &c);
  }
  CHECK(vkEndCommandBuffer(cmd));
  return cmd;
}

static VkResult submit(VkCommandBuffer cmd, VkFence fence) {
  VkSubmitInfo si = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
                     .commandBufferCount = 1,
                     .pCommandBuffers = &cmd};
  return vkQueueSubmit(queue, 1, &si, fence);
}

static VkFence fence(void) {
  VkFenceCreateInfo fi = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  VkFence f;
  CHECK(vkCreateFence(dev, &fi, NULL, &f));
  return f;
}

int main(int argc, char **argv) {
  const char *mode = argc > 1 ? argv[1] : "";
  int ok = !strcmp(mode, "ok"), okloop = !strcmp(mode, "okloop"), frag = !strcmp(mode, "frag"),
      grow_queued = !strcmp(mode, "grow-queued");
  if (!ok && !okloop && !frag && !grow_queued) {
    fprintf(stderr, "usage: vkhang <ok|okloop|frag|grow-queued>\n");
    return 2;
  }
  const char *e;
  uint32_t grow_size = (e = getenv("GROW_SIZE")) ? atoi(e) : 4096;
  uint32_t grow_tris = (e = getenv("GROW_TRIS")) ? atoi(e) : 512;

  VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                           .pApplicationName = "vkhang",
                           .apiVersion = VK_API_VERSION_1_3};
  VkInstanceCreateInfo ici = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                              .pApplicationInfo = &app};
  VkInstance inst;
  CHECK(vkCreateInstance(&ici, NULL, &inst));
  uint32_t n = 1;
  VkResult er = vkEnumeratePhysicalDevices(inst, &n, &phys);
  if ((er != VK_SUCCESS && er != VK_INCOMPLETE) || n == 0) {
    fprintf(stderr, "no Vulkan device\n");
    return 2;
  }
  VkPhysicalDeviceProperties props;
  vkGetPhysicalDeviceProperties(phys, &props);
  vkGetPhysicalDeviceMemoryProperties(phys, &memprops);
  uint32_t qf = 0, nqf = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(phys, &nqf, NULL);
  VkQueueFamilyProperties qfp[16];
  nqf = nqf > 16 ? 16 : nqf;
  vkGetPhysicalDeviceQueueFamilyProperties(phys, &nqf, qfp);
  while (qf < nqf && !(qfp[qf].queueFlags & VK_QUEUE_GRAPHICS_BIT)) qf++;
  float prio = 1;
  VkDeviceQueueCreateInfo qci = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
                                 .queueFamilyIndex = qf,
                                 .queueCount = 1,
                                 .pQueuePriorities = &prio};
  VkPhysicalDeviceVulkan13Features f13 = {
      .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .dynamicRendering = 1};
  VkDeviceCreateInfo dci = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
                            .pNext = &f13,
                            .queueCreateInfoCount = 1,
                            .pQueueCreateInfos = &qci};
  CHECK(vkCreateDevice(phys, &dci, NULL, &dev));
  vkGetDeviceQueue(dev, qf, 0, &queue);
  VkCommandPoolCreateInfo pci = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                 .queueFamilyIndex = qf};
  CHECK(vkCreateCommandPool(dev, &pci, NULL, &pool));
  printf("vkhang %s: pid=%d %s\n", mode, getpid(), props.deviceName);
  fflush(stdout);

  VkPushConstantRange pcr = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4};
  VkPipelineLayoutCreateInfo lci = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                    .pushConstantRangeCount = 1,
                                    .pPushConstantRanges = &pcr};
  CHECK(vkCreatePipelineLayout(dev, &lci, NULL, &layout));
  VkShaderModule vs_tri = module(vs_tri_spv, sizeof vs_tri_spv);
  VkShaderModule vs_heavy = module(vs_heavy_spv, sizeof vs_heavy_spv);
  VkShaderModule vs_grow = module(vs_grow_spv, sizeof vs_grow_spv);
  VkShaderModule fs_ok = module(fs_ok_spv, sizeof fs_ok_spv);
  VkShaderModule fs_hang = module(fs_hang_spv, sizeof fs_hang_spv);
  VkPipeline p_ok = pipeline(vs_tri, fs_ok), p_hang = pipeline(vs_tri, fs_hang),
             p_heavy = pipeline(vs_heavy, fs_ok), p_grow = pipeline(vs_grow, fs_ok);

  struct target small = make_target(256);
  // Host-visible 1-pixel readback.
  VkBufferCreateInfo bci = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                            .size = 4,
                            .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT};
  VkBuffer rb;
  CHECK(vkCreateBuffer(dev, &bci, NULL, &rb));
  VkMemoryRequirements mr;
  vkGetBufferMemoryRequirements(dev, rb, &mr);
  VkMemoryAllocateInfo mai = {
      .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
      .allocationSize = mr.size,
      .memoryTypeIndex = memtype(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
  VkDeviceMemory rbm;
  CHECK(vkAllocateMemory(dev, &mai, NULL, &rbm));
  CHECK(vkBindBufferMemory(dev, rb, rbm, 0));
  unsigned char *px;
  CHECK(vkMapMemory(dev, rbm, 0, 4, 0, (void **)&px));

  double t0 = now();
  if (ok || okloop) {
    int frames = 0, bad = 0;
    VkResult r = VK_SUCCESS;
    do {
      memset(px, 0, 4);
      VkFence f = fence();
      VkCommandBuffer cmd = record(p_ok, &small, 3, rb);
      r = submit(cmd, f);
      if (r == VK_SUCCESS) r = vkWaitForFences(dev, 1, &f, VK_TRUE, 10000000000ull);
      vkDestroyFence(dev, f, NULL);
      if (r == VK_SUCCESS) vkFreeCommandBuffers(dev, pool, 1, &cmd);
      frames++;
      bad += px[1] != 255;
      if (okloop) usleep(5000);
    } while (okloop && r == VK_SUCCESS && now() - t0 < 4.0);
    if (okloop)
      printf("  okloop: %d frames, %d bad, last pixel %u,%u,%u,%u result=%d\n", frames, bad,
             px[0], px[1], px[2], px[3], r);
    else
      printf("  result=%d pixel=%u,%u,%u,%u\n", r, px[0], px[1], px[2], px[3]);
    return r == VK_SUCCESS && px[1] == 255 && px[0] == 0 ? 0 : 1;
  }

  // Hang modes: everything submitted, then wait on the last fence as a frame would.
  VkFence last = fence();
  VkResult sr = VK_SUCCESS;
  if (grow_queued) {
    struct target big = make_target(grow_size);
    printf("  grow: %u triangles on %ux%u\n", grow_tris, grow_size, grow_size);
    sr = submit(record(p_heavy, &small, 300000, VK_NULL_HANDLE), VK_NULL_HANDLE);
    if (sr == VK_SUCCESS) sr = submit(record(p_hang, &small, 3, VK_NULL_HANDLE), VK_NULL_HANDLE);
    for (int i = 0; i < 4 && sr == VK_SUCCESS; i++)
      sr = submit(record(p_grow, &big, 3 * grow_tris, VK_NULL_HANDLE),
                  i == 3 ? last : VK_NULL_HANDLE);
  } else {
    sr = submit(record(p_hang, &small, 3, VK_NULL_HANDLE), last);
  }
  VkResult wr = sr == VK_SUCCESS ? vkWaitForFences(dev, 1, &last, VK_TRUE, 20000000000ull) : sr;
  printf("  %.3f s, submit=%d wait=%d\n", now() - t0, sr, wr);
  // A game's next frame.
  VkFence f2 = fence();
  VkResult nr = submit(record(p_ok, &small, 3, rb), f2);
  if (nr == VK_SUCCESS) nr = vkWaitForFences(dev, 1, &f2, VK_TRUE, 10000000000ull);
  printf("  next frame: %d\n", nr);
  if (sr == VK_ERROR_DEVICE_LOST || wr == VK_ERROR_DEVICE_LOST || nr == VK_ERROR_DEVICE_LOST) {
    printf("  PASS: hang reported as VK_ERROR_DEVICE_LOST\n");
    return 0;
  }
  printf("  no device loss reported\n");
  return 3;
}
