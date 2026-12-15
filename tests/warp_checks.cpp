#include "offscreen_car_audit.h"
#include <iostream>
#include <stdexcept>

namespace gt2view {
struct WarpAudit {
    static void run(VkSceneRenderer& r,int samples,bool multiview) {
        RenderOptions options;
        options.msaa=samples;
        r.SetOptions(options);
        r.CreateStereoTarget({256,256},VK_FORMAT_R8G8B8A8_UNORM,multiview);
        if(!r.EnableWarp(true)) throw std::runtime_error("warp pipeline unavailable");
        warp::Target target{};
        target.extent={64,64};
        auto mv=r.CreateImage(target.extent,VK_FORMAT_R16G16B16A16_SFLOAT,VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                              VK_SAMPLE_COUNT_1_BIT,VK_IMAGE_ASPECT_COLOR_BIT,2);
        auto depth=r.CreateImage(target.extent,VK_FORMAT_D32_SFLOAT,VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                                 VK_SAMPLE_COUNT_1_BIT,VK_IMAGE_ASPECT_DEPTH_BIT,2);
        target.image[0]=mv.image;target.image[1]=depth.image;
        for(int i=0;i<2;++i) {target.view[0][i]=mv.layer[i];target.view[1][i]=depth.layer[i];}
        auto out=r.CreateBuffer(32,VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        StereoViews views{};
        for(auto& m:views.worldVP) {m[0]=1;m[5]=-1;m[11]=-1;m[14]=.1f;}
        r.SetStereoViews(views);
        warp::Frame now{},prev{};
        now.time=30000000;now.rig=warp::identity();
        std::memcpy(now.vp,views.worldVP,sizeof(now.vp));
        prev=now;prev.time=10000000;
        now.origin[0]=.3f;
        now.rig[12]=.3;
        DrawItem item{};
        item.space=kSpaceWorld; item.vertexCount=6;
        for(int i=0;i<4;++i)item.mvp[5*i]=1;
        for(int test=0;test<4;++test) {
            warp::Uniform u{};
            warp::PoseD delta{};
            if(test==1) {
                prev.car[0]=warp::translation(0,0,-3);
                now.car[0]=warp::translation(.3,0,-3);
            }
            if(test==2) now.rig[12]=50;
            if(test==3) prev.time=0;
            const bool valid=warp::prepare(now,prev,u,delta);
            if(valid!=(test<2)) throw std::runtime_error("history/cut");
            r.SetWarp(target,u);
            r.DrawStereo({item},"",1);r.WaitFrame();
            vkResetCommandBuffer(r.cmd_,0);
            VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            vkBeginCommandBuffer(r.cmd_,&bi);
            for(int k=0;k<2;++k) {
                VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
                b.srcAccessMask=VK_ACCESS_MEMORY_WRITE_BIT; b.dstAccessMask=VK_ACCESS_TRANSFER_READ_BIT;
                b.oldLayout=k?VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                b.newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
                b.image=target.image[k];
                b.subresourceRange={VkImageAspectFlags(k?VK_IMAGE_ASPECT_DEPTH_BIT:VK_IMAGE_ASPECT_COLOR_BIT),0,1,0,2};
                vkCmdPipelineBarrier(r.cmd_,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&b);
                VkBufferImageCopy region{};
                region.bufferOffset=k?16:0;
                region.imageSubresource={b.subresourceRange.aspectMask,0,0,2};
                region.imageOffset={32,32,0}; region.imageExtent={1,1,1};
                vkCmdCopyImageToBuffer(r.cmd_,b.image,b.newLayout,out.buffer,1,&region);
            }
            vkEndCommandBuffer(r.cmd_);
            VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};si.commandBufferCount=1;si.pCommandBuffers=&r.cmd_;
            vkResetFences(r.device_,1,&r.fence_);
            if(vkQueueSubmit(r.queue_,1,&si,r.fence_)!=VK_SUCCESS) throw std::runtime_error("submit");
            r.WaitFrame();
            for(int v=0;v<2;++v) {
                const auto x=static_cast<const uint16_t*>(out.mapped)[4*v];
                const float z=static_cast<const float*>(out.mapped)[4+v];
                std::printf("samples=%d multiview=%d case=%d eye=%d x=%04x depth=%.5f\n",samples,int(multiview),test,v,unsigned(x),double(z));
                if(std::abs(z-(1.f-.1f/3))>.0001f || (test==0 ? (x<0xae64 || x>0xae68) : (x&0x7fff)>0x0100))
                    throw std::runtime_error("incorrect depth or motion");
            }
        }
        r.DestroyBuffer(out);r.DestroyImage(depth);r.DestroyImage(mv);r.EnableWarp(false);
    }
};
}

int main() try {
    Device device;
    gt2view::VkContext context(device.existing);
    gt2view::VkSceneRenderer renderer(context,{256,256},VK_FORMAT_R8G8B8A8_UNORM);
    std::vector<gt2view::SceneVertex> vertices;
    for(const auto& p:std::array<std::array<float,2>,6>{{{-1,-1},{1,-1},{1,1},{-1,-1},{1,1},{-1,1}}}) {
        gt2view::SceneVertex v{};v.pos[0]=p[0];v.pos[1]=p[1];v.pos[2]=-3;vertices.push_back(v);
    }
    renderer.SetVertices(0,vertices);
    for(bool multi:{true,false}) for(int samples:{1,4}) gt2view::WarpAudit::run(renderer,samples,multi);
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
