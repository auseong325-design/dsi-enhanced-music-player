// Draw inside the active theme. No second framebuffer, separate font or
// permanently reserved Wi-Fi sprites.
static void pc_ip_text(char *out, size_t len, uint32_t ip)
{
    snprintf(out,len,"%u.%u.%u.%u",(unsigned)(ip>>24),(unsigned)((ip>>16)&255),
             (unsigned)((ip>>8)&255),(unsigned)(ip&255));
}

static void draw_pc(const app_model_t *m)
{
    static const label_t states[] = {
        [PC_READY]     = {"PC와 파일 주고받기","Files & remote control"},
        [PC_STARTING]  = {"무선 장치 준비 중","Starting Wi-Fi"},
        [PC_SEARCH]    = {"저장한 WPA2 망 찾는 중","Finding saved WPA2 networks"},
        [PC_SELECT]    = {"연결할 Wi-Fi 선택","Choose a saved network"},
        [PC_JOIN]      = {"공유기 인증 중","Joining access point"},
        [PC_DHCP]      = {"IP 주소 받는 중","Getting an IP address"},
        [PC_DISCOVER]  = {"등록된 PC 찾는 중","Finding your PC"},
        [PC_MANUAL]    = {"PC 주소 입력","Enter PC address"},
        [PC_CALL]      = {"PC에 연결 중","Connecting to PC"},
        [PC_TLS]       = {"PC 인증서 확인 중","Checking PC certificate"},
        [PC_SIGNIN]    = {"카드 확인 중","Checking card"},
        [PC_LIVE]      = {"PC와 연결됨","Connected to PC"},
        [PC_ENDING]    = {"무선 연결 종료 중","Disconnecting"},
        [PC_NO_CARD]   = {"카드 등록 정보 없음","Card pairing missing"},
        [PC_NO_RADIO]  = {"무선 장치 시작 실패","Wi-Fi startup failed"},
        [PC_NO_SAVED]  = {"등록된 Wi-Fi가 없습니다","No saved networks"},
        [PC_NO_AP]     = {"저장한 WPA2 망이 없습니다","No saved WPA2 network in range"},
        [PC_NO_JOIN]   = {"공유기 인증 실패","Could not join access point"},
        [PC_NO_IP]     = {"IP 주소를 받지 못했습니다","No IPv4 address"},
        [PC_NO_LAN]    = {"사설 네트워크가 필요합니다","Private LAN required"},
        [PC_NO_SERVER] = {"PC를 찾지 못했습니다","PC not found"},
        [PC_NO_TCP]    = {"PC에 접속할 수 없습니다","PC unreachable"},
        [PC_NO_TLS]    = {"PC 인증서 확인 실패","PC verification failed"},
        [PC_NO_TOKEN]  = {"카드 인증 실패","Card verification failed"},
        [PC_NO_SEED]   = {"카드에 기록할 수 없습니다","Cannot update card seed"},
        [PC_CLOSED]    = {"PC 연결이 끝났습니다","Connection ended"},
        [PC_NO_RAM]    = {"여유 메모리가 부족합니다","Out of memory"},
        [PC_IDLE]      = {"5분간 사용하지 않아 종료","Offline after 5 min idle"},
        [PC_USB]       = {"실행할 때 USB 선택","Choose USB at launch"}
    };
    const pc_view *v=pc_status();
    unsigned p=v->phase;
    uint32_t hash=hi(hi(hi(hi(510,v->revision),m->locked),m->np.state),p);
    if (!changed(BOT,0,hs(hash,v->ssid))) return;
    fill(BOT,0,0,256,192,T->bg);
    if (!put_wide(BOT,"tab_on",0,0,168)) rect(BOT,0,0,168,TAB_H,T->accent);
    str(BOT,FONT_12,0,5,168,p==PC_USB?"USB  /  PC Link":"Wi-Fi  /  PC Link",T->tab_on_text,CENTER,false);
    pref_button(170,1,81,p==PC_LIVE,p==PC_USB?"DSpico":p==PC_LIVE?"TLS 1.2":"WPA2");
    const char *headline=local_label(states[p]);
    const char *a=NULL,*y=NULL,*line1="",*line2="",*line3="",*tip="";
    char here[40],there[40],progress[72],choice[42];
    char ip[20];
    pc_ip_text(ip,sizeof(ip),v->ip);
    snprintf(here,sizeof(here),"DSi   %s",ip);
    pc_ip_text(ip,sizeof(ip),v->peer);
    snprintf(there,sizeof(there),"PC    %s",ip);
#ifdef MUSIC_USB
    if (p==PC_USB)
    {
        line1=TX("A + X    본체 SD 에서 PC로","A + X    Internal SD to PC");
        line2=TX("A + R    카트리지 한 곡을 PC로","A + R    One cart track to PC");
        line3=TX("A + Y    PC 소리를 본체로","A + Y    PC sound to DSi");
        tip=TX("시작 시 SELECT로 선택 시간 연장","Hold SELECT at launch for more time");
        if (pico_usb_reserved())
        {
            headline=pico_usb_diagnostics();
            tip=TX("Wi-Fi는 일반 재생으로 다시 시작","Restart in Player for Wi-Fi");
        }
        else y="Y Wi-Fi";
    }
    else
#endif
    if (p==PC_READY || p>=PC_NO_CARD)
    {
#ifdef MUSIC_USB
        y="Y USB";
#endif
        a=p==PC_READY?TX("A 연결","A Connect"):TX("A 재시도","A Retry");
        line1=TX("본체 설정에서 WPS 버튼 등록","Register WPS in System Settings");
        line2=TX("고급 설정 4~6 · WPA2-AES","Advanced 4-6   /   WPA2-AES");
        line3=TX("PC에서 연결 대기를 켜세요","Start listening on the PC");
        tip=TX("같은 공유기 · 2.4 GHz","Same router   /   2.4 GHz");
        if (p==PC_NO_CARD || p==PC_NO_TLS || p==PC_NO_TOKEN || p==PC_NO_SEED)
        {
            line1=TX("카드를 PC에서 확인해 주세요","Check the card on the PC");
            line2="DSi-Music.exe";
            line3=TX("연결 탭에서 SD 카드 등록","Pair the SD in Connection");
            tip=TX("등록한 Windows 계정으로 실행","Use the same Windows account");
        }
        else if (p==PC_NO_SERVER || p==PC_NO_TCP || p==PC_NO_LAN || p==PC_CLOSED || p==PC_IDLE)
        {
            line1=TX("PC와 같은 사설망에 연결하세요","Join the same private LAN");
            line2=TX("PC 연결 대기와 방화벽 확인","Check PC listener and firewall");
            line3=TX("자동 검색 중 Y로 주소 입력","Press Y during PC search");
            tip=v->ip?here:"TCP 47731";
        }
        else if (p==PC_NO_JOIN || p==PC_NO_IP || p==PC_NO_RADIO)
        {
            line1=TX("본체 무선 설정을 확인하세요","Check wireless settings");
            line2=TX("WPA2 전용 · AES · 2.4 GHz","WPA2 only   /   AES   /   2.4 GHz");
            line3=TX("본체에서 연결 시험 후 재시도","Test the connection and retry");
            tip=v->ssid;
        }
    }
    else if (p==PC_MANUAL)
    {
        for (unsigned i=0;i<4;i++)
        {
            char number[8];
            snprintf(number,sizeof(number),"%u",(unsigned)((v->peer>>(24-i*8))&255));
            pref_button(5+63*i,66,56,i==v->octet,number);
        }
        line3=TX("좌우 선택 · 상하 조절 · L/R 10씩","Left/right · Up/down · L/R 10");
        tip=v->invalid_ip?TX("같은 사설망의 IP만 가능","Enter a local PC address"):here;
        if (!v->invalid_ip) a=TX("A 접속","A Join");
        y=TX("Y 자동","Y Find");
    }
    else if (p==PC_SELECT)
    {
        line1=v->ssid;
        snprintf(choice,sizeof(choice),"<   %u  /  %u   >",v->choice+1,v->choices);
        line2=choice;
        line3=TX("좌우로 네트워크 선택","Choose with left and right");
        tip=TX("본체에 등록한 망만 표시","Saved networks only");
        a=TX("A 선택","A Join");
    }
    else if (p==PC_LIVE && (v->transfer || v->result>=0))
    {
        headline=v->transfer?(v->receiving?TX("PC에서 받는 중","Receiving from PC"):TX("PC로 보내는 중","Sending to PC")):
                 v->result==LINK_OK?TX("전송 완료","Complete"):
                 v->result==LINK_STOP?TX("전송 취소","Cancelled"):TX("전송 실패","Transfer failed");
        line1=v->filename;
        unsigned percent=v->size?(unsigned)((uint64_t)v->done*100/v->size):v->transfer?0:100;
        snprintf(progress,sizeof(progress),"%u%%    %lu / %lu KiB    %lu KiB/s",percent,
                 (unsigned long)(v->done/1024),(unsigned long)(v->size/1024),(unsigned long)(v->rate/1024));
        line2=progress;
        rrect(BOT,13,107,230,6,T->line);
        if (percent) rect(BOT,13,107,230*percent/100,6,T->accent);
        tip=v->transfer?TX("전송 중에는 음악을 잠시 멈춥니다","Music pauses while transferring"):
            v->result==LINK_OK?(v->receiving?"SHA-256   /   OK":TX("PC에서 저장 결과 확인","Check the saved file on PC")):
            v->result==LINK_STOP?there:
            TX("PC에서 자세한 내용 확인","See PC for details");
        a=v->transfer?TX("A 취소","A Cancel"):TX("A 재생","A Play");
    }
    else
    {
        line1=v->ssid;
        line2=v->ip?here:TX("저장된 보안 연결만 사용","Saved WPA2 settings only");
        if (p==PC_DISCOVER)
        {
            line3=TX("PC에서 연결 대기를 켜세요","Start listening on the PC");
            y=TX("Y 주소","Y IP");
            tip=TX("Y로 PC 주소 직접 입력","Press Y to enter PC address");
        }
        else if (v->ip)
        {
            line3=there;
            if (p==PC_LIVE)
            {
                tip=TX("PC에서 전송 · L/R 곡 이동","Send on PC · L/R skip");
                a=TX("A 재생","A Play");
            }
        }
    }
    text_center(BOT,FONT_12,5,34,246,headline,T->text);
    text_center(BOT,FONT_12,8,61,240,line1,T->text);
    text_center(BOT,FONT_12,7,82,242,line2,T->text);
    text_center(BOT,FONT_12,5,103,246,line3,T->text);
    text_center(BOT,FONT_12,5,134,246,m->locked?TX("버튼 잠금","Keys locked"):tip,T->sub);
    pref_button(5,164,76,false,TX("B 닫기","B Close"));
    if (y) pref_button(89,164,76,false,y);
    if (a) pref_button(173,164,78,true,p==PC_LIVE && !v->transfer && m->np.state==PS_PLAYING?
                       TX("A 멈춤","A Pause"):a);
}
