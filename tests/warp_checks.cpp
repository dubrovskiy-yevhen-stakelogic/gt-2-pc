#include "offscreen_car_audit.h"
#include "../tools/gt2game/quest_refresh_profiles.h"
#include "game/shell/shared_vr_settings.h"
#include <sstream>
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
        for (VkExtent2D extent : {VkExtent2D{192,224}, VkExtent2D{320,288}, VkExtent2D{256,256}}) {
            r.CreateStereoTarget(extent,VK_FORMAT_R8G8B8A8_UNORM,multiview);
            if (r.stereoExtent_.width != extent.width || r.stereoExtent_.height != extent.height ||
                !r.EnableWarp(true)) throw std::runtime_error("warp resize failed");
        }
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
        for(auto& m:views.hudVP) m[0]=m[5]=m[15]=1;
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
        for(int test=0;test<10;++test) {
            warp::Uniform u{};
            warp::PoseD delta{};
            if(test==1) {
                prev.car[0]=warp::translation(0,0,-3);
                now.car[0]=warp::translation(.3,0,-3);
            }
            if(test==2) now.rig[12]=50;
            if(test==3) prev.time=0;
            if(test==4) { prev.time=10000000; now.rig[12]=.3; now.car[0]={}; }
            if(test>=5) {
                // Advance the cockpit by 75 cm. Road points should expand radially,
                // while the dashboard stays fixed relative to the driver.
                now.origin[0]=0; now.origin[2]=-.75f;
                now.rig=warp::translation(0,0,-.75);
                now.local=0; prev.car[0]=warp::identity(); now.car[0]=now.rig;
                item.cabinDepth=test==6 ? 1 : 0;
            }
            if(test>=7) {
                // The rig is moving forward but the floating rim stays in place.
                // The player car deliberately moves sideways relative to the rig.
                item.cabinDepth=2;
                prev.car[0][12]=.3;
                prev.wheel=now.wheel=warp::identity();
                if(test==8)prev.wheel[12]=.3;
                if(test==9)prev.camera=6;
            }
            const bool valid=warp::prepare(now,prev,u,delta);
            if(valid!=(test<2 || (test>=4 && test!=9))) throw std::runtime_error("history/cut");
            r.SetWarp(target,u);
            // The second submission must see the updated positions while the
            // preceding command buffer may still be reading the first set.
            const auto* src=r.VertexAt(0,6);
            std::vector<SceneVertex> quad(src,src+6);
            auto shifted=quad;
            for(auto& vertex:shifted)vertex.pos[2]=-6;
            r.BeginFrameUploads();
            r.SetVertices(0,shifted);
            r.DrawStereo({item},"",1);
            const auto preceding=r.cmd_;
            r.SetWarp(target,u);
            r.BeginFrameUploads();
            std::array<uint16_t,1024> row{};
            row.fill(test%2?0x7fff:0x001f);
            r.UploadVram(0,1,row.data());
            for(auto& vertex:quad)vertex.flags=kTextured|kRawTexture|(2u<<8);
            r.SetVertices(0,quad);
            auto hud=item;
            hud.space=kSpaceScreen;
            hud.mvp[10]=0;
            hud.mvp[14]=.5f;
            if(test==4)r.DrawStereo({item,hud},"",1);
            else r.DrawStereo({item},"",1);
            r.WaitFrame();
            if(r.decodedUpload_.buffer && (r.decoded_.pixels.empty() ||
               !r.decoded_.pixels.front() || *static_cast<const uint32_t*>(r.decodedUpload_.mapped)!=r.decoded_.pixels.front()))
                throw std::runtime_error("stale decoded texture in overlapped submission");
            if(r.useDynamicRendering_ && r.decodedUpload_.buffer && preceding==r.cmd_)
                throw std::runtime_error("stereo command buffer was not rotated");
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
                region.imageOffset={test>=5?40:32,test>=5?40:32,0}; region.imageExtent={1,1,1};
                vkCmdCopyImageToBuffer(r.cmd_,b.image,b.newLayout,out.buffer,1,&region);
            }
            vkEndCommandBuffer(r.cmd_);
            VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};si.commandBufferCount=1;si.pCommandBuffers=&r.cmd_;
            vkResetFences(r.device_,1,&r.fence_);
            if(vkQueueSubmit(r.queue_,1,&si,r.fence_)!=VK_SUCCESS) throw std::runtime_error("submit");
            r.WaitFrame();
            for(int v=0;v<2;++v) {
                const auto x=static_cast<const uint16_t*>(out.mapped)[4*v];
                const auto y=static_cast<const uint16_t*>(out.mapped)[4*v+1];
                if(test==5 && (x<0x2ac9 || x>0x2ad1 || y<0xaac9 || y>0xaad1))
                    throw std::runtime_error("incorrect forward cockpit flow");
                if(test==6 && (y&0x7fff)>0x0100) throw std::runtime_error("moving dashboard");
                const float z=static_cast<const float*>(out.mapped)[4+v];
                std::printf("samples=%d multiview=%d case=%d eye=%d x=%04x depth=%.5f\n",samples,int(multiview),test,v,unsigned(x),double(z));
                if(std::abs(z-(test==4?.95f:1.f-.1f/3))>.0001f || ((test==0 || test==8) ? (x<0xae64 || x>0xae68) : test!=5 && (x&0x7fff)>0x0100))
                    throw std::runtime_error("incorrect depth or motion");
            }
        }
        std::vector<uint16_t> strip(416*104);
        const auto* vertices=r.VertexAt(0,6);
        const std::vector<SceneVertex> original(vertices,vertices+6);
        for(bool stereo:{true,false}) for(int channel:{0,2}) {
            auto colored=original;
            for(auto& v:colored){v.flags=0;v.color[channel]=1;}
            r.SetVertices(0,colored);
            auto scene=item;
            if(!stereo) {scene.mvp[10]=0;scene.mvp[14]=.5f;}
            std::fill(strip.begin(),strip.end(),0);
            r.CapturePauseStrip({scene},1,strip.data(),stereo);
            const auto center=strip[52*416+208];
            if(((center>>(5*channel))&31)<20 || ((center>>(5*(2-channel)))&31)>4)
                throw std::runtime_error("stale pause preview or incorrect color");
        }
        r.SetVertices(0,original);
        r.DestroyBuffer(out);r.DestroyImage(depth);r.DestroyImage(mv);r.EnableWarp(false);
    }
};
}

static void CheckQuestProfiles() {
    const std::vector<int> rates{72,90,120,36,45};
    gt2game::QuestRefreshProfiles p;
    p.Load("vr_refresh","36");
    if(p.Rate(rates)!=45 || p.Rate({72,36})!=72)
        throw std::runtime_error("GT2 default or native fallback");
    p.imported=true;
    if(p.Rate(rates)!=36 || !p.Cycle(p.gt2,true,rates,1) || p.gt2!=0 || p.Rate(rates)!=36)
        throw std::runtime_error("inactive profile affected GT4");
    if(!p.Cycle(p.gt4,true,rates,1) || p.Rate(rates)!=45 || !p.Cycle(p.native,false,rates,1))
        throw std::runtime_error("profile selection");
    std::ostringstream saved;
    p.Save(saved);
    std::istringstream input(gt2::shell::VrPreferences(saved.str()));
    gt2game::QuestRefreshProfiles restored;
    for(std::string line;std::getline(input,line);) {
        const auto eq=line.find('=');
        restored.Load(line.substr(0,eq),line.substr(eq+1));
    }
    if(restored.Rate(rates)!=90)throw std::runtime_error("native GT2 refresh after reload");
    restored.imported=true;
    if(restored.Rate(rates)!=45)throw std::runtime_error("GT4 refresh after reload");
    restored.imported=false;
    if(restored.Rate(rates)!=90)throw std::runtime_error("GT2 refresh on return");
}

int main() try {
    CheckQuestProfiles();
    // A car straddling the eye plane can cover the full viewport. A car
    // behind the viewer must not enter any of the depth bins.
    gt2view::warp::Uniform bins{};
    auto projection=gt2view::warp::identity();
    projection[11]=-1;
    projection[15]=0;
    gt2view::warp::binActor(bins,0,15,projection);
    gt2view::warp::binActor(bins,1,0,gt2view::warp::mul(projection,gt2view::warp::translation(0,0,10)));
    for(int i=0;i<32;++i) {
        if(bins.bins[0][i][0]!=0x8000 || bins.bins[0][i][1]!=0x8000 || bins.bins[1][i][2]!=0)
            throw std::runtime_error("motion-vector bin bounds");
    }
    Device device;
    gt2view::VkContext context(device.existing);
    gt2view::VkSceneRenderer renderer(context,{256,256},VK_FORMAT_R8G8B8A8_UNORM);
    std::vector<gt2view::SceneVertex> vertices;
    for(const auto& p:std::array<std::array<float,2>,6>{{{-1,-1},{1,-1},{1,1},{-1,-1},{1,1},{-1,1}}}) {
        gt2view::SceneVertex v{};v.pos[0]=p[0];v.pos[1]=p[1];v.pos[2]=-3;vertices.push_back(v);
    }
    renderer.SetVertices(0,vertices);
    for(bool multi:{true,false}) for(int samples:{1,2,4}) gt2view::WarpAudit::run(renderer,samples,multi);
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
