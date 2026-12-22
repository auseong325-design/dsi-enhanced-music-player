// Draw inside the active theme. No second framebuffer, separate font or
// permanently reserved Wi-Fi sprites.
static void pc_ip_text(char *out, size_t len, uint32_t ip)
{
    snprintf(out,len,"%u.%u.%u.%u",(unsigned)(ip>>24),(unsigned)((ip>>16)&255),
             (unsigned)((ip>>8)&255),(unsigned)(ip&255));
}

#ifdef MUSIC_USB
// The USB page of the same panel. Shown only for a recognized DSpico, or
// while a session still holds Slot-1.
static const char *usb_note(unsigned note)
{
    static const label_t notes[] = {
        [USB_NOTE_NONE]      = {"",""},
        [USB_NOTE_NO_TRACK]  = {"먼저 곡을 재생하세요","Play a track first"},
        [USB_NOTE_VIEWER]    = {"문서·영상을 닫고 시작하세요","Close the document or video"},
        [USB_NOTE_OUTPUT]    = {"소리 출력을 넘길 수 없습니다","Audio output is busy"},
        [USB_NOTE_TOO_LARGE] = {"카트리지 곡은 10 MiB까지","Cart tracks up to 10 MiB"},
        [USB_NOTE_NO_RAM]    = {"메모리가 부족합니다","Out of memory"},
        [USB_NOTE_READ]      = {"카트리지 곡을 읽지 못했습니다","Cannot read the cart track"},
        [USB_NOTE_NO_CART]   = {"DSpico가 응답하지 않습니다","DSpico not responding"},
        [USB_NOTE_IPC]       = {"본체 응답이 없습니다","No reply from the console"},
        [USB_NOTE_CANCELLED] = {"취소했습니다","Cancelled"},
        [USB_NOTE_RELEASED]  = {"해제 완료 · 케이블을 뽑아도 됩니다","Released. Safe to unplug."}
    };
    return local_label(notes[note<=USB_NOTE_RELEASED?note:USB_NOTE_NONE]);
}

static void draw_usb(const app_model_t *m,const usb_view_t *u)
{
    const char *headline="",*line1="",*line2="",*line3="",*tip="";
    const char *a=NULL,*y=NULL,*b=TX("B 닫기","B Close");
    char stat[72];
    bool speaker=u->kind==USB_KIND_SPEAKER,lit=false;
    stat[0]=0;
    switch (u->step)
    {
    case USB_STEP_MENU:
    {
        headline=u->note?usb_note(u->note):!u->present?usb_note(USB_NOTE_NO_CART):
                 TX("USB로 PC와 소리 주고받기","PC audio over USB");
        static const label_t rows[2] = {
            {"DSi 소리를 PC로 보내기","Send DSi sound to the PC"},
            {"PC 소리를 DSi로 듣기","Play PC sound on the DSi"}
        };
        const char *detail[2] = {
            u->send_note?usb_note(u->send_note):
                u->ram?TX("카트리지 곡: 이 한 곡을 담아 반복","Cart track: buffered, repeats"):
                       TX("본체 SD 재생 목록을 그대로","Internal SD queue as it plays"),
            u->speaker_note?usb_note(u->speaker_note):
                TX("음악은 멈춘 자리에서 기다림","Music waits where it stopped")
        };
        for (int i=0;i<2;i++)
        {
            bool ready=!(i?u->speaker_note:u->send_note);
            pref_button(8,54+36*i,240,u->row==i,local_label(rows[i]));
            text_center(BOT,FONT_12,8,76+36*i,240,detail[i],ready?T->sub:T->text);
        }
        tip=TX("끝낼 때는 B 해제 후 케이블 분리","To end: B Release, then unplug");
        if (!(u->row?u->speaker_note:u->send_note)) a=TX("A 시작","A Start");
        if (!pico_usb_reserved()) y="Y Wi-Fi";
        break;
    }
    case USB_STEP_LOADING:
    {
        headline=TX("카트리지 곡을 메모리에 담는 중","Buffering the cart track");
        line1=u->name;
        unsigned percent=u->size?(unsigned)((uint64_t)u->done*100/u->size):0;
        snprintf(stat,sizeof(stat),"%u%%    %lu / %lu KiB",percent,
                 (unsigned long)(u->done/1024),(unsigned long)(u->size/1024));
        line2=stat;
        rrect(BOT,13,107,230,6,T->line);
        if (percent) rect(BOT,13,107,230*percent/100,6,T->accent);
        tip=TX("음악은 계속 재생됩니다","Music keeps playing");
        b=TX("B 취소","B Cancel");
        break;
    }
    case USB_STEP_STARTING:
        headline=TX("USB 시작 중","Starting USB");
        line1=TX("잠시만 기다려 주세요","One moment");
        b=TX("B 해제","B Release");
        break;
    case USB_STEP_ENDING:
        headline=TX("USB 해제 중","Releasing USB");
        line1=TX("잠시만 기다려 주세요","One moment");
        tip=TX("끝날 때까지 케이블을 그대로","Keep the cable in until done");
        b=NULL;
        break;
    case USB_STEP_FAULT:
        headline=u->cause==USB_LOST_SPENT?TX("USB를 더 시작할 수 없습니다","No more USB starts"):
                                          TX("USB 연결이 끊겼습니다","USB session lost");
        line1=u->cause==USB_LOST_BUSY?TX("본체 타이머가 사용 중입니다","A console timer is in use"):
              u->cause==USB_LOST_SLOT?TX("카트리지가 빠졌거나 꺼졌습니다","Cartridge removed or off"):
              u->cause==USB_LOST_SPENT?TX("전원을 켠 뒤 3번 모두 썼습니다","All 3 starts since power-on used"):
              u->cause==USB_LOST_SILENT?TX("본체 응답이 없습니다","No reply from the console"):
                                        TX("카트리지가 응답하지 않았습니다","The cartridge did not answer");
        line2=u->cause==USB_LOST_BUSY?TX("B 해제 · Wi-Fi 뒤라면 앱 재실행","B Release. After Wi-Fi, relaunch"):
              u->cause==USB_LOST_SPENT?TX("케이블을 뽑고 본체 전원을 껐다 켜기","Unplug, then power off and on"):
                                      TX("A 다시 시도 · B 해제","A Retry   /   B Release");
        tip=TX("해제 전에는 카트리지 파일을 쉽니다","Cart files rest until released");
        if (u->cause!=USB_LOST_SPENT) a=TX("A 재시도","A Retry");
        b=TX("B 해제","B Release");
        break;
    case USB_STEP_DEAD:
        headline=TX("카트리지가 응답하지 않습니다","The cartridge is silent");
        line1=TX("USB 케이블을 먼저 뽑으세요","Unplug the USB cable first");
        line2=TX("본체 전원을 껐다가 다시 켜세요","Then turn the console off and on");
        line3=TX("본체 SD 음악은 계속 됩니다","Internal SD music still plays");
        tip=TX("그때까지 카트리지 파일을 쉽니다","Cart files rest until then");
        a=TX("A 다시 확인","A Check again");
        break;
    default:
        b=TX("B 해제","B Release");
        switch (u->state)
        {
        case USB_HOST:
            headline=TX("PC가 장치를 확인하는 중","The PC is reading the device");
            line1=TX("잠시만 기다려 주세요","One moment");
            break;
        case USB_REPLUG:
            headline=TX("PC에 다시 연결하는 중","Reconnecting to the PC");
            snprintf(stat,sizeof(stat),TX("자동 재시도 %u / 3","Automatic retry %u of 3"),(unsigned)u->replugs);
            line1=stat;
            break;
        case USB_READY:
            headline=TX("PC와 연결됨","Connected to the PC");
            line1=speaker?TX("PC 소리 출력을 이 장치로 선택","Select this device as PC output"):
                          TX("PC에서 USB 모니터를 켜세요","Start the USB monitor on the PC");
            line2=speaker?"DSi Music Speaker":"DSi Music USB Audio Lab";
            break;
        case USB_IDLE:
            headline=TX("소리를 기다리는 중","Waiting for audio");
            line1=speaker?TX("PC에서 소리를 재생하세요","Play something on the PC"):
                          TX("PC에서 USB 모니터를 켜세요","Start the USB monitor on the PC");
            line2=speaker?"DSi Music Speaker":"DSi Music USB Audio Lab";
            break;
        case USB_STREAM:
            headline=speaker?TX("PC 소리 재생 중","Playing PC sound"):TX("PC로 보내는 중","Sending to the PC");
            snprintf(stat,sizeof(stat),TX("48 kHz · 16비트 · 끊김 %u","48 kHz   /   16 bit   /   gaps %u"),
                     (unsigned)u->errors);
            line1=stat;
            if (!speaker) line2=u->quiet?TX("소리는 PC에서만 납니다","Only the PC plays"):
                                         TX("본체와 PC에서 함께 재생","The console plays along");
            break;
        case USB_SLEEP:
            headline=TX("PC 절전 또는 케이블 분리","PC asleep or cable out");
            line1=TX("다시 연결하면 이어집니다","Reconnect to continue");
            break;
        default:
            if (u->replugs>=3)
            {
                headline=TX("PC가 인식하지 못했습니다","The PC did not recognize it");
                line1=TX("케이블을 뽑았다 다시 꽂으세요","Unplug and plug the cable again");
                line2=TX("다른 USB 단자 · 데이터 케이블","Another port   /   a data cable");
            }
            else
            {
                headline=TX("PC 연결을 기다리는 중","Waiting for the PC");
                line1=TX("DSpico의 USB 단자를 PC에 연결","Plug the DSpico into the PC");
                line2=TX("데이터 케이블이 필요합니다","A data cable is required");
            }
            break;
        }
        if (speaker)
        {
            static char volume[48];
            snprintf(volume,sizeof(volume),u->muted?TX("음소거","Muted"):TX("음량 %u%%","Volume %u%%"),
                     (unsigned)u->volume*5);
            line3=volume;
            tip=TX("상하 음량 · A 음소거","Up/down volume   /   A mute");
            a=u->muted?TX("A 소리","A Unmute"):TX("A 음소거","A Mute");
        }
        else
        {
            line3=u->name;
            tip=u->ram?TX("상하 음량 · 좌우 10초","Up/down volume   /   Left/right 10 s"):
                       TX("상하 음량 · 좌우 10초 · L/R 곡","Volume   /   Seek 10 s   /   L/R skip");
            a=m->np.state==PS_PLAYING?TX("A 멈춤","A Pause"):TX("A 재생","A Play");
            y=TX("Y 본체 소리","Y Console");
            lit=!u->quiet;
        }
        break;
    }
    text_center(BOT,FONT_12,5,31,246,headline,T->text);
    if (u->step!=USB_STEP_MENU)
    {
        text_center(BOT,FONT_12,8,61,240,line1,T->text);
        text_center(BOT,FONT_12,7,82,242,line2,T->text);
        if (u->step!=USB_STEP_LOADING) text_center(BOT,FONT_12,5,103,246,line3,T->text);
    }
    text_center(BOT,FONT_12,5,136,246,m->locked?TX("버튼 잠금","Keys locked"):tip,T->sub);
    if (b) pref_button(5,164,76,false,b);
    if (y) pref_button(89,164,76,lit,y);
    if (a) pref_button(173,164,78,true,a);
}
#endif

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
        [PC_USB]       = {"USB 연결","USB link"}
    };
    const pc_view *v=pc_status();
    unsigned p=v->phase;
    uint32_t hash=hi(hi(hi(hi(510,v->revision),m->locked),m->np.state),p);
#ifdef MUSIC_USB
    // The USB page repaints on its own revisions, and the Wi-Fi page when
    // a DSpico comes or goes (the Y button).
    const usb_view_t *usb=pico_usb_view();
    bool usb_offered=pico_usb_present();
    hash=hi(hi(hash,p==PC_USB?usb->revision:0),usb_offered);
#endif
    if (!changed(BOT,0,hs(hash,v->ssid))) return;
    fill(BOT,0,0,256,192,T->bg);
    if (!put_wide(BOT,"tab_on",0,0,168)) rect(BOT,0,0,168,TAB_H,T->accent);
    str(BOT,FONT_12,0,5,168,p==PC_USB?"USB  /  PC Link":"Wi-Fi  /  PC Link",T->tab_on_text,CENTER,false);
    pref_button(170,1,81,p==PC_LIVE,p==PC_USB?"DSpico":p==PC_LIVE?"TLS 1.2":"WPA2");
#ifdef MUSIC_USB
    if (p==PC_USB) { draw_usb(m,usb); return; }
#endif
    const char *headline=local_label(states[p]);
    const char *a=NULL,*y=NULL,*line1="",*line2="",*line3="",*tip="";
    char here[40],there[40],progress[72],choice[42];
    char ip[20];
    pc_ip_text(ip,sizeof(ip),v->ip);
    snprintf(here,sizeof(here),"DSi   %s",ip);
    pc_ip_text(ip,sizeof(ip),v->peer);
    snprintf(there,sizeof(there),"PC    %s",ip);
    if (p==PC_READY || p>=PC_NO_CARD)
    {
#ifdef MUSIC_USB
        if (usb_offered) y="Y USB";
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
