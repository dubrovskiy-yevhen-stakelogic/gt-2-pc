// Menu panel coordinates use the native 800 x 600 menu plane.
struct GamePanel : NativeCanvas {
    static constexpr uint32_t white=0xf7f8fa, muted=0xb7bcc6, red=0xe0182c;
    void Image(float x,float y,float w,float h,int u,int v,int tw,int th,uint32_t color,bool photo=false,float slant=0) {
        const auto start=vertices.size();
        Quad(x,y,w,h,color);
        for(size_t i=0;i<6;++i) {
            auto& a=vertices[start+i];
            a.flags=gt2view::kTextured|gt2view::kOverlay;
            a.clut=photo?0:0x474c5950u;
            a.page=(fontRow+v)<<16 | uint32_t(u);
            a.texel[0]=i==1||i==2||i==4 ? float(tw) : 0.f;
            a.texel[1]=i==2||i>=4 ? float(th) : 0.f;
            if(!a.texel[1])a.pos[0]+=slant/400;
        }
    }
    void Label(float x,float y,std::string s,float size,uint32_t color=white,float limit=710,bool center=false,float lean=0) {
        float width=0;
        for(auto& ch:s) {
            if(ch<32 || ch>126)ch=' ';
            width+=vrAdvance[ch-32];
        }
        if(!width)return;
        const float scale=std::min(size/20.f,limit/width);
        if(center)x-=width*scale*.5f;
        for(char ch:s) {
            int n=ch-32;
            if(n)Image(x-scale,y-12*scale,22*scale,24*scale,672+n%16*22,n/16*24,22,24,color,false,lean);
            x+=vrAdvance[n]*scale;
        }
    }
    void Stroke(float x,float y,float a,float b,float thick=2,uint32_t col=white) {
        const float dx=a-x,dy=b-y,k=.5f*thick/std::max(.01f,std::sqrt(dx*dx+dy*dy));
        const auto first=vertices.size();
        Quad(x,y,0,0,col);
        for(int i=0;i<6;++i) {
            auto& p=vertices[first+i];
            const bool end=i==1||i==2||i==4;
            const float t=i==2||i>=4?k:-k;
            p.pos[0]+=((end?dx:0)-dy*t)/400;
            p.pos[1]+=((end?dy:0)+dx*t)/300;
        }
    }
    void Arc(float x,float y,float r,float thick=2,uint32_t col=white,float start=0,float span=6.2831853f) {
        for(int i=0;i<32;++i) {
            float a=start+span*i/32,b=start+span*(i+1)/32;
            Stroke(x+r*std::cos(a),y+r*std::sin(a),x+r*std::cos(b),y+r*std::sin(b),thick,col);
        }
    }
    void Card(float x,float y,float w,float h,bool active) {
        Quad(x,y,w,h,active?0xff5863:0x42454c);
        Quad(x+1,y+1,w-2,h-2,active?red:0x24272e);
        Quad(x+1,y+h-5,w-2,4,active?0xc8071b:0x20232a);
    }
    void Icon(int id,float x,float y) {
        auto l=[&](float a,float b,float c,float d){Stroke(x+a,y+b,x+c,y+d,2.6f);};
        switch(id) {
        case 0:
            l(-21,-15,21,-15);l(20,-15,20,10);l(-20,-15,-20,10);l(-21,10,21,10);l(0,10,0,17);l(-11,17,11,17);break;
        case 1:
            for(int i=-1;i<=1;++i){float p=i==0?9.f:-7.f;l(-20,12.f*i,p-4,12.f*i);l(p+4,12.f*i,20,12.f*i);Arc(x+p,y+12.f*i,4,2.4f);}break;
        case 2:
            Arc(x,y+7,20,2.8f,white,3.14f,3.15f);l(-20,7,-20,13);l(20,7,20,13);
            l(0,7,11,-6);Arc(x,y+7,3);l(-13,14,13,14);l(-14,1,-11,2);l(-8,-6,-6,-3);l(0,-9,0,-5);break;
        case 3:
            l(-22,-7,0,-18);l(0,-18,22,-7);
            for(float i=-7;i<=9;i+=8){l(-22,i,0,i+10);l(0,i+10,22,i);}break;
        case 4:
            l(-16,-12,16,-12);l(-16,-12,-23,12);l(16,-12,23,12);
            l(-23,12,-18,15);l(23,12,18,15);l(-18,15,-8,6);l(18,15,8,6);l(-8,6,8,6);
            l(-14,-2,-5,-2);l(-9.5f,-6,-9.5f,2);Arc(x+8,y,1.5f);Arc(x+13,y-5,1.5f);break;
        case 5:
            Arc(x,y,19,3);Arc(x,y,5,2.5f);l(-18,-4,-4,-1);l(18,-4,4,-1);l(0,5,0,19);break;
        case 6:
            l(-15,-18,-15,19);l(-15,-17,17,-17);l(17,-17,17,4);l(-15,4,17,4);
            for(int a=0;a<4;++a)for(int b=0;b<3;++b)if((a+b)%2==0)Quad(x-15+a*8,y-17+b*7,8,7,white);break;
        case 7:
            l(-13,-17,13,-17);l(-12,-17,-12,-6);l(12,-17,12,-6);Arc(x,y-6,12,2.5f,white,0,3.142f);
            for(float a:{-1.f,1.f}){l(12*a,-13,20*a,-13);l(20*a,-13,18*a,-4);l(18*a,-4,11*a,0);}
            l(0,6,0,16);l(-11,17,11,17);break;
        case 8:
            for(int i=0;i<18;++i)Quad(x-7+i,y-12+i*.65f,1.1f,24-i*1.3f,white);break;
        case 9: Arc(x,y,12,2.6f,white,-1,5.14f);l(0,-15,0,1);break;
        }
    }
    void Header(const std::string& name) {
        Quad(16,24,768,552,0x474a50);
        Quad(17,25,766,550,0x101216);
        Quad(17,25,766,104,0x08090c);
        if(!pauseStrip.empty())Image(367,25,416,104,256,0,416,104,white,true);
        else for(int i=0;i<13;++i)Stroke(495+i*17.f,128,559+i*17.f,26,11,i==10?red:0x202329);
        Quad(17,129,766,1,0x494c53);
        for(int i=0;i<3;++i)Stroke(45+i*10.f,80,61+i*10.f,48,7,i==2?red:white);
        Label(90,64,"GT2",35,white,90,false,8);
        if(VrMode())Label(162,64,"VR",35,red,70,false,8);
        Label(45,105,name,20,white,315);
    }
    void Hint(float x,const char* letter,const char* name) {
        Arc(x,535,11,1.8f);Label(x,535,letter,15,white,17,true);Label(x+19,535,name,17);
    }
    void Draw(const std::string& title,const std::vector<std::string>& rows,int sel,const std::string& status,const std::string& footer) {
        const bool home=(title.starts_with("GT2 VR / MENU") || title.starts_with("GT2 / MENU")) && rows.size()==10;
        const bool discs=title=="GRAN TURISMO 2 / SELECT DISC";
        const bool loading=title=="GRAN TURISMO 2" && sel<0;
        Header(home?std::string("PAUSE   /   v")+gt2::kVersion:discs?"SELECT DISC":loading?"LOADING":title.starts_with("GT2 VR / ")?title.substr(9):title.starts_with("GT2 / ")?title.substr(6):title);
        if(home) {
            constexpr const char* labels[]={"Graphics","Options","HUD","Content","Controls","Cockpit","Race settings","Campaign"};
            for(int i=0;i<8;++i) {
                float x=36+184.f*(i%4),y=147+120.f*(i/4);
                Card(x,y,176,112,sel==i);
                Icon(i,x+88,y+40);
                Label(x+88,y+85,labels[i],21,white,159,true);
            }
            Card(36,394,476,67,sel==8);Icon(8,202,428);Label(228,428,"Resume",29);
            Card(520,394,244,67,sel==9);Icon(9,606,428);Label(631,428,"Quit",25);
            Label(40,493,status,17,muted,719);
        } else if(discs) {
            const int first=sel/3*3;
            Label(40,158,"GAME LIBRARY",17,muted);
            Label(670,158,std::to_string(sel+1)+" / "+std::to_string(rows.size()),17,white,85);
            for(int i=first;i<std::min(first+3,int(rows.size()));++i) {
                const float y=183+(i-first)*108.f;
                Card(36,y,728,99,i==sel);
                Arc(91,y+49,28,3);Arc(91,y+49,8,2);
                Arc(91,y+49,21,4,white,3.6f,.8f);Arc(91,y+49,21,4,white,.46f,.8f);
                auto split=rows[i].rfind(" - ");
                Label(150,y+34,rows[i].substr(0,split),23,white,550);
                if(split!=std::string::npos)Label(150,y+67,rows[i].substr(split+3),18,i==sel?white:muted,550);
                Stroke(721,y+40,730,y+49);Stroke(730,y+49,721,y+58);
            }
        } else if(loading) {
            Label(400,295,rows.front(),28,white,660,true);
            Quad(290,339,220,3,red);
        } else {
            const size_t first=sel<0?0:size_t(sel)/10*10;
            for(size_t i=first;i<std::min(rows.size(),first+10);++i) {
                float y=141+34.f*float(i-first);
                const bool submenu=rows[i].ends_with("...");
                const bool active=int(i)==sel;
                const uint32_t ink=submenu && !active ? 0x85dcff : white;
                Quad(36,y,728,32,active?red:submenu?0x123449:i%2?0x1b1e24:0x22252b);
                if (submenu) {
                    Label(51,y+16,rows[i].substr(0,rows[i].size()-3),19,ink,650);
                    Label(731,y+16,">",21,ink,24);
                } else Label(51,y+16,rows[i].substr(0,85),19,ink,690);
            }
            Label(40,498,status,16,muted,rows.size()>10?610.f:715.f);
            if(rows.size()>10)Label(682,498,std::to_string(first/10+1)+" / "+std::to_string((rows.size()+9)/10),17,white,76);
        }
        Quad(36,home||discs?511.f:522.f,728,1,0x41444c);
        if(home || discs) {
            const bool pad=VrMode() || footer.starts_with("D-pad");
            Label(400,561,std::string(pad?"L3   /   ":"F7   /   ")+repositoryUrl,16,muted,715,true);
            if(!pad) {
                Label(40,535,home?"Arrows   /   Navigate":"Arrows   /   Select disc",17,muted);
                Label(495,535,home?"Enter   Select       Esc   Back":"Enter   Start       Esc   Exit",17,white,255);
                return;
            }
            Label(40,535,std::string(VrMode()?"Left stick":"D-pad")+(home?"   /   Navigate":"   /   Select disc"),17,muted);
            Hint(577,"A",home?"Select":"Start");Hint(685,"B",home?"Back":"Exit");
        } else if(!loading)Label(40,548,footer,17,white,714);
    }
};
