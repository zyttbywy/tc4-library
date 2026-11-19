<?xml version="1.0" encoding="ASCII"?>
<ResourceModel:App xmi:version="2.0" xmlns:xmi="http://www.omg.org/XMI" xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" xmlns:ResourceModel="http://www.infineon.com/Davex/Resource.ecore" name="EGTM_TIM_CH_CONFIG" URI="http://resources/4.1.2/app/EGTM_TIM_CH_CONFIG/1" description="This APP is used to configure eGTM TIM channel" mode="NOTSHARABLE" version="4.1.2" minDaveVersion="4.2.4" instanceLabel="EGTM_TIM_CH_CONFIG_1" appLabel="">
  <properties provideInit="true"/>
  <virtualSignals name="IN" URI="http://resources/4.1.2/app/EGTM_TIM_CH_CONFIG/1/vs_egtm_tim_slice_in" hwSignal="timin" hwResource="//@hwResources.0" visible="true"/>
  <virtualSignals name="AUXIN" URI="http://resources/4.1.2/app/EGTM_TIM_CH_CONFIG/1/vs_egtm_tim_slice_auxin" hwSignal="auxin" hwResource="//@hwResources.0" visible="true"/>
  <virtualSignals name="INT" URI="http://resources/4.1.2/app/EGTM_TIM_CH_CONFIG/1/vs_egtm_tim_slice_interrupt" hwSignal="irq" hwResource="//@hwResources.0" visible="true"/>
  <virtualSignals name="EXTCAP" URI="http://resources/4.1.2/app/EGTM_TIM_CH_CONFIG/1/vs_egtm_tim_slice_ext_capture" hwSignal="ext_capture" hwResource="//@hwResources.0" visible="true"/>
  <requiredApps URI="http://resources/4.1.2/app/EGTM_TIM_CH_CONFIG/1/appres_egtm_generic" requiredAppName="EGTM_GENERIC" requiringMode="SHARABLE">
    <downwardMapList xsi:type="ResourceModel:App" href="../../EGTM_GENERIC/v4_1_6/EGTM_GENERIC_0.app#/"/>
  </requiredApps>
  <hwResources name="Channel" URI="http://resources/4.1.2/app/EGTM_TIM_CH_CONFIG/1/hwres_egtm_tim_slice" resourceGroupUri="peripheral/egtm/0/cluster/0/tim/ch/1" solverVariable="true" constraintType="GLOBAL_RESOURCE" mResGrpUri="peripheral/egtm/0/cluster/sv0/tim/ch/*">
    <downwardMapList xsi:type="ResourceModel:ResourceGroup" href="../../../HW_RESOURCES/EGTM0/EGTM0_0.dd#//@provided.876"/>
    <solverVarMap index="4">
      <value variableName="sv0" solverValue="0"/>
    </solverVarMap>
    <solverVarMap index="4">
      <value variableName="sv0" solverValue="0"/>
    </solverVarMap>
  </hwResources>
</ResourceModel:App>
