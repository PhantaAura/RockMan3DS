// Included alongside the other BotUI3DS drawing methods.
void BotUI3DS::drawUpdates(const Settings3DS& settings) {
    label(68,7,164,.49f,"Software Updates",kWhite,false);
    button(240,4,76,29,"Back",10);
    char text[96];
    label(70,38,240,.45f,"Installed    " DASH_VERSION,kSilver,false);
    if(latest.revision) snprintf(text,sizeof text,"%s    Preview %u",
        update_result==UPDATE_UNAVAILABLE?"Last seen":"Latest",latest.revision);
    else strcpy(text,"Latest    Unknown");
    label(70,59,240,.45f,text,kWhite,false);
    for(int row=0;row<4 && row*40<(int)strlen(latest.notes);row++){
        snprintf(text,sizeof text,"%.40s",latest.notes+row*40);
        label(70,81+row*15,240,.36f,text,kSilver,false);
    }
    const char* status = "Check for a newer preview.";
    if(report_sending) status="Wait for the report to finish.";
    else if(checking) status=download_job?"Downloading and verifying...":"Checking for updates...";
    else if(confirm_download) status=download_dsx?"Save 3DSX to updates/?":"Save CIA to updates/?";
    else switch(update_result){
        case UPDATE_READY: status=update_available()?"Update available":"Up to date"; break;
        case UPDATE_SAVED: status="Saved in /3ds/RockManDash2/updates/"; break;
        case UPDATE_EXISTS: status="File exists. Nothing overwritten."; break;
        case UPDATE_STORAGE: status="Check SD space and available memory."; break;
        case UPDATE_MISMATCH: status="Verification failed. File discarded."; break;
        case UPDATE_UNAVAILABLE: case UPDATE_FAILED:
            status=update_network==NET_CANCEL?"Interrupted. Retry when ready.":
                update_network==NET_TLS?"TLS error. Check system date.":
                update_network==NET_DNS?"DNS failed. Check connection.":
                update_network==NET_OK?"Invalid release information.":
                update_detail==404?"Release feed or file unavailable.":
                update_result==UPDATE_FAILED?"Download failed. Retry.":"Check failed. Try again.";
            break;
    }
    label(68,142,244,.40f,status,kGold,true);
    if(confirm_download)
        button(66,161,248,29,download_dsx?"Format: 3DSX  (tap to change)":"Format: CIA  (tap to change)",110);
    else button(66,161,248,29,settings.updateAlerts?"Update alerts: On":"Update alerts: Off",110);
    if(checking || report_sending)return;
    button(66,195,119,39,confirm_download?"Cancel":"Check now",111);
    if(update_available())button(190,195,124,39,confirm_download?"Save file":"Download",112);
}
