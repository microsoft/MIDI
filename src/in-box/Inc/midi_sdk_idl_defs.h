// Copyright (c) Microsoft Corporation and Contributors.
// Licensed under the MIT License
// ============================================================================
// This is part of the Windows MIDI Services WinRT API and should be used
// in your Windows application via an official binary distribution.
// Further information: https://aka.ms/midi
// ============================================================================

#pragma once

#ifndef MIDI_SDK_IDL_DEFS
#define MIDI_SDK_IDL_DEFS


// Windows MIDI Services Client API UUID format
// Standard first four fields 8087b303-0519-c0de-31d1
// last field format ccxxxxxxxxxx for stand-alone interfaces
// last field format ddxxxxxxxxxx for exclusive-to non-static default interfaces
// last field format eexxxxxxxxxx for exclusive-to static interfaces
// last field format ffxxxxxxxxxx for factory / constructor interfaces
//
// A commented-out ffxxxxxxxxxx entry means a class factory was considered for that runtimeclass
// but is not appropriate: the class has only a default constructor, which activates through
// IActivationFactory, so midlrt emits no factory interface and the UUID would never be used.
// The value stays reserved here so it is not handed to something else later.


// ============================================================================
// Windows.Devices.Midi2 : Interface number 001

#define UUID_IMidiApiStatics                                                8087b303-0519-c0de-31d1-ee0010000000
#define UUID_IMidiApiStatics2                                               8087b303-0519-c0de-31d1-ee0010000002

#define UUID_IMidiChannel									                8087b303-0519-c0de-31d1-dd0010001000
#define UUID_IMidiChannelStatics							                8087b303-0519-c0de-31d1-ee0010001000
#define UUID_IMidiChannelFactory							                8087b303-0519-c0de-31d1-ff0010001000

#define UUID_IMidiGroup										                8087b303-0519-c0de-31d1-dd0010002000
#define UUID_IMidiGroupStatics								                8087b303-0519-c0de-31d1-ee0010002000
#define UUID_IMidiGroupFactory								                8087b303-0519-c0de-31d1-ff0010002000

#define UUID_IMidiUniversalSystemExclusiveChannel			                8087b303-0519-c0de-31d1-dd0010003000
#define UUID_IMidiUniversalSystemExclusiveChannelStatics	                8087b303-0519-c0de-31d1-ee0010003000
#define UUID_IMidiUniversalSystemExclusiveChannelFactory	                8087b303-0519-c0de-31d1-ff0010003000

#define UUID_IMidiClockStatics								                8087b303-0519-c0de-31d1-ee0010004000

#define UUID_IMidiMessage32									                8087b303-0519-c0de-31d1-dd0010005032
#define UUID_IMidiMessage32Statics							                8087b303-0519-c0de-31d1-ee0010005032
#define UUID_IMidiMessage32Factory							                8087b303-0519-c0de-31d1-ff0010005032

#define UUID_IMidiMessage64									                8087b303-0519-c0de-31d1-dd0010005064
#define UUID_IMidiMessage64Statics							                8087b303-0519-c0de-31d1-ee0010005064
#define UUID_IMidiMessage64Factory							                8087b303-0519-c0de-31d1-ff0010005064

#define UUID_IMidiMessage96									                8087b303-0519-c0de-31d1-dd0010005096
#define UUID_IMidiMessage96Statics							                8087b303-0519-c0de-31d1-ee0010005096
#define UUID_IMidiMessage96Factory							                8087b303-0519-c0de-31d1-ff0010005096

#define UUID_IMidiMessage128								                8087b303-0519-c0de-31d1-dd0010005128
#define UUID_IMidiMessage128Statics							                8087b303-0519-c0de-31d1-ee0010005128
#define UUID_IMidiMessage128Factory							                8087b303-0519-c0de-31d1-ff0010005128

#define UUID_IMidiEndpointConnection						                8087b303-0519-c0de-31d1-dd0010006000
#define UUID_IMidiEndpointConnectionStatics					                8087b303-0519-c0de-31d1-ee0010006000

#define UUID_IMidiEndpointConnectionSettings			                    8087b303-0519-c0de-31d1-dd0010007000
#define UUID_IMidiEndpointConnectionSettingsFactory	                        8087b303-0519-c0de-31d1-ff0010007000

#define UUID_IMidiMessageReceivedEventArgs					                8087b303-0519-c0de-31d1-dd0010008000

#define UUID_IMidiSession									                8087b303-0519-c0de-31d1-dd0010009000
#define UUID_IMidiSessionStatics							                8087b303-0519-c0de-31d1-ee0010009000

#define UUID_IMidiUniversalPacket							                "8087b303-0519-c0de-31d1-cc001000F010"
#define UUID_IMidiEndpointConnectionSource					                "8087b303-0519-c0de-31d1-cc001000F030"
#define UUID_IMidiEndpointMessageProcessingPlugin			                "8087b303-0519-c0de-31d1-cc001000F040"
#define UUID_IMidiMessageReceivedEventSource				                "8087b303-0519-c0de-31d1-cc001000F050"


// ============================================================================
// Windows.Devices.Midi2.ClientPlugins : Interface number 002

#define UUID_IMidiChannelEndpointListener					                8087b303-0519-c0de-31d1-dd0020001000
//#define UUID_IMidiChannelEndpointListenerFactory			                8087b303-0519-c0de-31d1-ff0020001000

#define UUID_IMidiGroupEndpointListener						                8087b303-0519-c0de-31d1-dd0020002000
//#define UUID_IMidiGroupEndpointListenerFactory				                8087b303-0519-c0de-31d1-ff0020002000

#define UUID_IMidiMessageTypeEndpointListener				                8087b303-0519-c0de-31d1-dd0020003000
//#define UUID_IMidiMessageTypeEndpointListenerFactory		                8087b303-0519-c0de-31d1-ff0020003000


// ============================================================================
// Windows.Devices.Midi2.Diagnostics  : Interface number 003

#define UUID_IMidiDiagnosticsStatics						                8087b303-0519-c0de-31d1-ee0030001000
#define UUID_IMidiServicePingResponse                                       8087b303-0519-c0de-31d1-dd0030002000
#define UUID_IMidiServicePingResponseSummary				                8087b303-0519-c0de-31d1-dd0030003000

// ============================================================================
// Windows.Devices.Midi2.Enumeration : Interface number 004

#define UUID_IMidiEndpointDeviceInformation					                8087b303-0519-c0de-31d1-dd004000a000
#define UUID_IMidiEndpointDeviceInformationStatics			                8087b303-0519-c0de-31d1-ee004000a000

#define UUID_IMidiEndpointDeviceInformationAddedEventArgs	                8087b303-0519-c0de-31d1-dd004000b000
#define UUID_IMidiEndpointDeviceInformationRemovedEventArgs	                8087b303-0519-c0de-31d1-dd004000c000
#define UUID_IMidiEndpointDeviceInformationUpdatedEventArgs	                8087b303-0519-c0de-31d1-dd004000d000

#define UUID_IMidiEndpointDeviceWatcher						                8087b303-0519-c0de-31d1-dd004000e000
#define UUID_IMidiEndpointDeviceWatcherStatics				                8087b303-0519-c0de-31d1-ee004000e000

#define UUID_IMidiFunctionBlock								                8087b303-0519-c0de-31d1-dd004000f000
#define UUID_IMidiFunctionBlockStatics						                8087b303-0519-c0de-31d1-ee004000f000
//#define UUID_IMidiFunctionBlockFactory  					                8087b303-0519-c0de-31d1-ff004000f000

#define UUID_IMidiGroupTerminalBlock						                8087b303-0519-c0de-31d1-dd0040010000
#define UUID_IMidiGroupTerminalBlockStatics					                8087b303-0519-c0de-31d1-ee0040010000

#define UUID_IMidiDeclaredDeviceIdentity						            8087b303-0519-c0de-31d1-dd0040011000
#define UUID_IMidiDeclaredDeviceIdentityFactory					            8087b303-0519-c0de-31d1-ff0040011000

#define UUID_IMidiDeclaredEndpointInfo                                      8087b303-0519-c0de-31d1-dd0040012000
#define UUID_IMidiDeclaredEndpointInfoFactory                               8087b303-0519-c0de-31d1-ff0040012000

#define UUID_IMidiDeclaredStreamConfiguration                               8087b303-0519-c0de-31d1-dd0040013000
#define UUID_IMidiDeclaredStreamConfigurationFactory                        8087b303-0519-c0de-31d1-ff0040013000

#define UUID_IMidiEndpointTransportSuppliedInfo                             8087b303-0519-c0de-31d1-dd0040014000
#define UUID_IMidiEndpointTransportSuppliedInfoFactory                      8087b303-0519-c0de-31d1-ff0040014000

#define UUID_IMidiEndpointUserSuppliedInfo                                  8087b303-0519-c0de-31d1-dd0040015000
#define UUID_IMidiEndpointUserSuppliedInfoFactory                           8087b303-0519-c0de-31d1-ff0040015000

#define UUID_IMidi1PortNameTableEntry                                       8087b303-0519-c0de-31d1-dd0040016000
#define UUID_IMidiEndpointDevicePropertyHelperStatics		                8087b303-0519-c0de-31d1-ee0040018000
#define UUID_IMidiEndpointDeviceHelperStatics				                8087b303-0519-c0de-31d1-ee0040019000

#define UUID_IMidiLegacyPortDeviceInformation					            8087b303-0519-c0de-31d1-dd004001A000
#define UUID_IMidiLegacyPortDeviceInformationStatics                        8087b303-0519-c0de-31d1-ee004001A000

#define UUID_IMidiLegacyPortDeviceInformationAddedEventArgs	                8087b303-0519-c0de-31d1-dd004001B000
#define UUID_IMidiLegacyPortDeviceInformationRemovedEventArgs	            8087b303-0519-c0de-31d1-dd004001C000
#define UUID_IMidiLegacyPortDeviceInformationUpdatedEventArgs	            8087b303-0519-c0de-31d1-dd004001D000

#define UUID_IMidiLegacyPortDeviceWatcher                                   8087b303-0519-c0de-31d1-dd004001E000
#define UUID_IMidiLegacyPortDeviceWatcherStatics				            8087b303-0519-c0de-31d1-ee004001E000

#define UUID_IMidiParentDeviceInformation                                   8087b303-0519-c0de-31d1-dd004001F000



// ============================================================================
// Windows.Devices.Midi2.Reporting : Interface number 005

#define UUID_IMidiReportingStatics							                8087b303-0519-c0de-31d1-ee0050001000
#define UUID_IMidiServiceSessionInfo						                8087b303-0519-c0de-31d1-dd0050002000
#define UUID_IMidiServiceSessionConnectionInfo                              8087b303-0519-c0de-31d1-dd0050003000
#define UUID_IMidiServiceTransportPluginInfo                                8087b303-0519-c0de-31d1-dd0050004000

// ============================================================================
// Windows.Devices.Midi2.ServiceConfig : Interface number 006

#define UUID_IMidiServiceTransportPluginConfigManagerStatics                8087b303-0519-c0de-31d1-ee0060001000

#define UUID_IMidiServiceEndpointCustomizationConfig                        8087b303-0519-c0de-31d1-dd0060002000
#define UUID_IMidiServiceEndpointCustomizationConfigFactory                 8087b303-0519-c0de-31d1-ff0060002000

#define UUID_IMidiServiceTransportCommand                                   8087b303-0519-c0de-31d1-dd0060003000
#define UUID_IMidiServiceTransportCommandFactory                            8087b303-0519-c0de-31d1-ff0060003000

#define UUID_IMidiServiceTransportCommonCommandsStatics                     8087b303-0519-c0de-31d1-ee0060004000

#define UUID_IMidiServiceConfigEndpointMatchCriteria                        8087b303-0519-c0de-31d1-dd0060005000
#define UUID_IMidiServiceConfigEndpointMatchCriteriaStatics                 8087b303-0519-c0de-31d1-ee0060005000
//#define UUID_IMidiServiceConfigEndpointMatchCriteriaFactory                 8087b303-0519-c0de-31d1-ff0060005000

#define UUID_IMidiServiceTransportPluginConfig				                "8087b303-0519-c0de-31d1-cc0060006000"

#define UUID_IMidiServiceConfigResponse                                     8087b303-0519-c0de-31d1-dd0060007000

#define UUID_IMidiServiceConfigSaveResponse                                 8087b303-0519-c0de-31d1-dd0060008000

#define UUID_IMidiServiceEndpointCustomizationRemovalConfig                 8087b303-0519-c0de-31d1-dd0060009000
#define UUID_IMidiServiceEndpointCustomizationRemovalConfigFactory          8087b303-0519-c0de-31d1-ff0060009000

#define UUID_IMidiServiceEndpointCustomizationProvenance                    8087b303-0519-c0de-31d1-dd006000a000

#define UUID_IMidiServiceEndpointCustomization                              8087b303-0519-c0de-31d1-dd006000b000

// ============================================================================
// Windows.Devices.Midi2.CapabilityInquiry : Interface number 007

#define UUID_IMidiUniqueId									                8087b303-0519-c0de-31d1-dd0070001000
#define UUID_IMidiUniqueIdStatics							                8087b303-0519-c0de-31d1-ee0070001000
#define UUID_IMidiUniqueIdFactory                                           8087b303-0519-c0de-31d1-ff0070001000

// Property Exchange resources. Each is a strongly typed view of one JSON resource.

#define UUID_IMidiProgramListEntry                                          8087b303-0519-c0de-31d1-dd0070002000
#define UUID_IMidiProgramListEntryStatics                                   8087b303-0519-c0de-31d1-ee0070002000
#define UUID_IMidiProgramListEntryFactory                                   8087b303-0519-c0de-31d1-ff0070002000

#define UUID_IMidiProgramList                                               8087b303-0519-c0de-31d1-dd0070003000
#define UUID_IMidiProgramListStatics                                        8087b303-0519-c0de-31d1-ee0070003000

#define UUID_IMidiResourceLink                                              8087b303-0519-c0de-31d1-dd0070004000
#define UUID_IMidiResourceLinkStatics                                       8087b303-0519-c0de-31d1-ee0070004000
#define UUID_IMidiResourceLinkFactory                                       8087b303-0519-c0de-31d1-ff0070004000

#define UUID_IMidiChannelListEntry                                          8087b303-0519-c0de-31d1-dd0070005000
#define UUID_IMidiChannelListEntryStatics                                   8087b303-0519-c0de-31d1-ee0070005000
#define UUID_IMidiChannelListEntryFactory                                   8087b303-0519-c0de-31d1-ff0070005000

#define UUID_IMidiChannelList                                               8087b303-0519-c0de-31d1-dd0070006000
#define UUID_IMidiChannelListStatics                                        8087b303-0519-c0de-31d1-ee0070006000

#define UUID_IMidiDeviceInfo                                                8087b303-0519-c0de-31d1-dd0070007000
#define UUID_IMidiDeviceInfoStatics                                         8087b303-0519-c0de-31d1-ee0070007000
#define UUID_IMidiDeviceInfoFactory                                         8087b303-0519-c0de-31d1-ff0070007000

#define UUID_IMidiResourceListEntry                                         8087b303-0519-c0de-31d1-dd0070008000
#define UUID_IMidiResourceListEntryStatics                                  8087b303-0519-c0de-31d1-ee0070008000
#define UUID_IMidiResourceListEntryFactory                                  8087b303-0519-c0de-31d1-ff0070008000

#define UUID_IMidiResourceList                                              8087b303-0519-c0de-31d1-dd0070009000
#define UUID_IMidiResourceListStatics                                       8087b303-0519-c0de-31d1-ee0070009000

#define UUID_IMidiCapabilityInquiryMessage                                  8087b303-0519-c0de-31d1-dd0070010000
#define UUID_IMidiCapabilityInquiryMessageStatics                           8087b303-0519-c0de-31d1-ee0070010000

#define UUID_IMidiProfileId                                                 8087b303-0519-c0de-31d1-dd0070011000
#define UUID_IMidiProfileIdStatics                                          8087b303-0519-c0de-31d1-ee0070011000
#define UUID_IMidiProfileIdFactory                                          8087b303-0519-c0de-31d1-ff0070011000

#define UUID_IMidiCapabilityInquiryMessageBuilderStatics                    8087b303-0519-c0de-31d1-ee0070012000

// The initiator session, and the answers it hands back.

#define UUID_IMidiCapabilityInquiryResponder                                8087b303-0519-c0de-31d1-dd0070013000

#define UUID_IMidiPropertyExchangeResponse                                  8087b303-0519-c0de-31d1-dd0070014000

#define UUID_IMidiProfileInquiryResponse                                    8087b303-0519-c0de-31d1-dd0070015000

#define UUID_IMidiCapabilityInquiryMessageReceivedEventArgs                 8087b303-0519-c0de-31d1-dd0070016000

#define UUID_IMidiCapabilityInquirySession                                  8087b303-0519-c0de-31d1-dd0070017000
#define UUID_IMidiCapabilityInquirySessionStatics                           8087b303-0519-c0de-31d1-ee0070017000

#define UUID_IMidiCapabilityInquiryDeviceResponder                          8087b303-0519-c0de-31d1-dd0070018000

#define UUID_IMidiPropertySubscription                                      8087b303-0519-c0de-31d1-dd0070019000

#define UUID_IMidiPropertySubscriptionUpdatedEventArgs                      8087b303-0519-c0de-31d1-dd007001a000

// MidiCapabilityInquiryApiContract 2, added after Preview 15

#define UUID_IMidiCapabilityInquiryMessage2                                 8087b303-0519-c0de-31d1-dd0070010002
#define UUID_IMidiProfileId2                                                8087b303-0519-c0de-31d1-dd0070011002
#define UUID_IMidiCapabilityInquiryMessageBuilderStatics2                   8087b303-0519-c0de-31d1-ee0070012002
#define UUID_IMidiPropertyExchangeResponse2                                 8087b303-0519-c0de-31d1-dd0070014002
#define UUID_IMidiProfileInquiryResponse2                                   8087b303-0519-c0de-31d1-dd0070015002
#define UUID_IMidiCapabilityInquirySession2                                 8087b303-0519-c0de-31d1-dd0070017002
#define UUID_IMidiCapabilityInquiryDeviceResponder2                         8087b303-0519-c0de-31d1-dd0070018002

#define UUID_IMidiProfileAddress                                            8087b303-0519-c0de-31d1-dd007001b000
#define UUID_IMidiProfileAddressStatics                                     8087b303-0519-c0de-31d1-ee007001b000

#define UUID_IMidiDeviceProfileState                                        8087b303-0519-c0de-31d1-dd007001c000

#define UUID_IMidiProfileChangeRequest                                      8087b303-0519-c0de-31d1-dd007001d000

#define UUID_IMidiProfileChangeRequestedEventArgs                           8087b303-0519-c0de-31d1-dd007001e000

#define UUID_IMidiUnansweredInquiryReceivedEventArgs                        8087b303-0519-c0de-31d1-dd007001f000

#define UUID_IMidiMuidInvalidatedEventArgs                                  8087b303-0519-c0de-31d1-dd0070020000

#define UUID_IMidiPropertyExchangeCodecStatics                              8087b303-0519-c0de-31d1-ee0070021000

#define UUID_IMidiPropertySetRequest                                        8087b303-0519-c0de-31d1-dd0070022000

#define UUID_IMidiPropertySetRequestedEventArgs                             8087b303-0519-c0de-31d1-dd0070023000

#define UUID_IMidiMessageReportGroup                                        8087b303-0519-c0de-31d1-dd0070024000

#define UUID_IMidiMessageReportRequestedEventArgs                           8087b303-0519-c0de-31d1-dd0070025000

#define UUID_IMidiAllProfilesResponse                                       8087b303-0519-c0de-31d1-dd0070026000

#define UUID_IMidiProfileDetailsResponse                                    8087b303-0519-c0de-31d1-dd0070027000

#define UUID_IMidiEndpointProductInstanceIdResponse                         8087b303-0519-c0de-31d1-dd0070028000

#define UUID_IMidiProfileChangeResponse                                     8087b303-0519-c0de-31d1-dd0070029000

#define UUID_IMidiProcessInquiryCapabilitiesResponse                        8087b303-0519-c0de-31d1-dd007002a000

#define UUID_IMidiMessageReportResponse                                     8087b303-0519-c0de-31d1-dd007002b000


// ========== Utilities : Interface number 0E ========================================================================


// ============================================================================
// Windows.Devices.Midi2.Utilities.Message : Interface number 00E01

#define UUID_IMidiMessageBuilderStatics						                8087b303-0519-c0de-31d1-ee00E0101000
#define UUID_IMidiMessageConverterStatics					                8087b303-0519-c0de-31d1-ee00E0102000
#define UUID_IMidiMessageHelperStatics						                8087b303-0519-c0de-31d1-ee00E0103000
#define UUID_IMidiStreamMessageBuilderStatics				                8087b303-0519-c0de-31d1-ee00E0104000
#define UUID_IMidiSystemExclusive7MessageHelperStatics                      8087b303-0519-c0de-31d1-ee00E0105000
#define UUID_IMidiSystemExclusive7MessageBuilderStatics                     8087b303-0519-c0de-31d1-ee00E0109000
//#define UUID_IMidiUniversalSystemExclusive7MessageBuilderStatics            8087b303-0519-c0de-31d1-ee00E0106000

#define UUID_IMidiBytestreamToUmpMessageConverterState                      8087b303-0519-c0de-31d1-dd00E0108000
//#define UUID_IMidiBytestreamToUmpMessageConverterStateFactory               8087b303-0519-c0de-31d1-ff00E0108000

// ============================================================================
// Windows.Devices.Midi2.Utilities.SysExTransfer : Interface number 00E03


#define UUID_IMidiSystemExclusiveSendProgress                               8087b303-0519-c0de-31d1-dd00E0301000

#define UUID_IMidiSystemExclusiveSenderStatics			   	                8087b303-0519-c0de-31d1-ee00E0302000

#define UUID_IMidiSystemExclusiveReceivedEventArgs                          8087b303-0519-c0de-31d1-dd00E0303000

#define UUID_IMidiSystemExclusiveReceiver                                   8087b303-0519-c0de-31d1-dd00E0304000
#define UUID_IMidiSystemExclusiveReceiverFactory                            8087b303-0519-c0de-31d1-ff00E0304000

// ============================================================================
// Windows.Devices.Midi2.Utilities.Sequencing : Interface number 00E04

#define UUID_IMidiSequenceTextEvent                                         8087b303-0519-c0de-31d1-dd00E0401000

#define UUID_IMidiSequenceLyricLine                                         8087b303-0519-c0de-31d1-dd00E0402000

#define UUID_IMidiSequenceTrack                                             8087b303-0519-c0de-31d1-dd00E0403000

#define UUID_IMidiSequence                                                  8087b303-0519-c0de-31d1-dd00E0404000

#define UUID_IMidiSequenceTrackRouting                                      8087b303-0519-c0de-31d1-dd00E0405000
//#define UUID_IMidiSequenceTrackRoutingFactory                               8087b303-0519-c0de-31d1-ff00E0405000

#define UUID_IMidiSequencePlayer                                            8087b303-0519-c0de-31d1-dd00E0406000
#define UUID_IMidiSequencePlayerStatics                                     8087b303-0519-c0de-31d1-ee00E0406000
#define UUID_IMidiSequencePlayerFactory                                     8087b303-0519-c0de-31d1-ff00E0406000

// MidiSequencingUtilityApiContract 2
#define UUID_IMidiSequencePlayer2                                           8087b303-0519-c0de-31d1-dd00E0406002

#define UUID_IMidiSequenceBuilder                                           8087b303-0519-c0de-31d1-dd00E0407000

// ============================================================================
// Windows.Devices.Midi2.Utilities.Files : Interface number 00E05

#define UUID_IMidiFileReadOptions                                           8087b303-0519-c0de-31d1-dd00E0501000
//#define UUID_IMidiFileReadOptionsFactory                                    8087b303-0519-c0de-31d1-ff00E0501000

#define UUID_IMidiFileReadResult                                            8087b303-0519-c0de-31d1-dd00E0502000

#define UUID_IMidiStandardFileReaderStatics                                 8087b303-0519-c0de-31d1-ee00E0503000

#define UUID_IMidiFileWriteOptions                                          8087b303-0519-c0de-31d1-dd00E0504000
//#define UUID_IMidiFileWriteOptionsFactory                                   8087b303-0519-c0de-31d1-ff00E0504000

#define UUID_IMidiFileWriteResult                                           8087b303-0519-c0de-31d1-dd00E0505000

#define UUID_IMidiStandardFileWriterStatics                                 8087b303-0519-c0de-31d1-ee00E0506000


// ========== Transports : Interface number 0F ========================================================================


// ============================================================================
// Windows.Devices.Midi2.Endpoints.BasicLoopback  : Interface number 00F01

#define UUID_IMidiBasicLoopbackManagerStatics		            8087b303-0519-c0de-31d1-ee00F0101000

#define UUID_IMidiBasicLoopbackCreationConfig		            8087b303-0519-c0de-31d1-dd00F0102000
#define UUID_IMidiBasicLoopbackCreationConfigFactory            8087b303-0519-c0de-31d1-ff00F0102000

#define UUID_IMidiBasicLoopbackRemovalConfig		            8087b303-0519-c0de-31d1-dd00F0103000
#define UUID_IMidiBasicLoopbackRemovalConfigFactory	            8087b303-0519-c0de-31d1-ff00F0103000

#define UUID_IMidiBasicLoopbackCreationResponse                 8087b303-0519-c0de-31d1-dd00F0104000
#define UUID_IMidiBasicLoopbackRemovalResponse                  8087b303-0519-c0de-31d1-dd00F0105000
#define UUID_IMidiBasicLoopbackUpdateResponse                   8087b303-0519-c0de-31d1-dd00F0106000

#define UUID_IMidiBasicLoopbackEntry                            8087b303-0519-c0de-31d1-dd00F0107000   

#define UUID_IMidiBasicLoopbackEndpointDefinition               8087b303-0519-c0de-31d1-dd00F0108000   
#define UUID_IMidiBasicLoopbackEndpointDefinitionFactory        8087b303-0519-c0de-31d1-ff00F0108000   

#define UUID_IMidiBasicLoopbackSavedEntry                       8087b303-0519-c0de-31d1-dd00F0109000

#define UUID_IMidiBasicLoopbackUpdateConfig                     8087b303-0519-c0de-31d1-dd00F010A000
#define UUID_IMidiBasicLoopbackUpdateConfigFactory              8087b303-0519-c0de-31d1-ff00F010A000


// ============================================================================
// Windows.Devices.Midi2.Transports.Loopback : Interface number 00F02

#define UUID_IMidiLoopbackManagerStatics			            8087b303-0519-c0de-31d1-ee00F0201000

#define UUID_IMidiLoopbackCreationConfig			            8087b303-0519-c0de-31d1-dd00F0202000
#define UUID_IMidiLoopbackCreationConfigFactory		            8087b303-0519-c0de-31d1-ff00F0202000

#define UUID_IMidiLoopbackRemovalConfig				            8087b303-0519-c0de-31d1-dd00F0203000
#define UUID_IMidiLoopbackRemovalConfigFactory		            8087b303-0519-c0de-31d1-ff00F0203000

#define UUID_IMidiLoopbackCreationResponse                      8087b303-0519-c0de-31d1-dd00F0204000
#define UUID_IMidiLoopbackRemovalResponse                       8087b303-0519-c0de-31d1-dd00F0205000
#define UUID_IMidiLoopbackUpdateResponse                        8087b303-0519-c0de-31d1-dd00F0206000

#define UUID_IMidiLoopbackEntry                                 8087b303-0519-c0de-31d1-dd00F0207000
#define UUID_IMidiLoopbackEndpointEntry                         8087b303-0519-c0de-31d1-dd00F0208000

#define UUID_IMidiLoopbackEndpointDefinition                    8087b303-0519-c0de-31d1-dd00F0209000
#define UUID_IMidiLoopbackEndpointDefinitionFactory             8087b303-0519-c0de-31d1-ff00F0209000

#define UUID_IMidiLoopbackSavedEntry                            8087b303-0519-c0de-31d1-dd00F020A000

#define UUID_IMidiLoopbackUpdateConfig                          8087b303-0519-c0de-31d1-dd00F020B000
#define UUID_IMidiLoopbackUpdateConfigFactory                   8087b303-0519-c0de-31d1-ff00F020B000


// ============================================================================
// Windows.Devices.Midi2.Transports.Network : Interface number 00F03

#define UUID_IMidiNetworkTransportManagerStatics                8087b303-0519-c0de-31d1-ee00F0301000

#define UUID_IMidiNetworkHostCreationConfig                     8087b303-0519-c0de-31d1-dd00F0302000
#define UUID_IMidiNetworkHostCreationConfigStatics              8087b303-0519-c0de-31d1-ee00F0302000
//#define UUID_IMidiNetworkHostCreationConfigFactory              8087b303-0519-c0de-31d1-ff00F0302000

#define UUID_IMidiNetworkHostCreationResponse                   8087b303-0519-c0de-31d1-dd00F0303000

#define UUID_IMidiNetworkHostRemovalConfig                      8087b303-0519-c0de-31d1-dd00F0304000
#define UUID_IMidiNetworkHostRemovalConfigFactory               8087b303-0519-c0de-31d1-ff00F0304000

#define UUID_IMidiNetworkHostRemovalResponse                    8087b303-0519-c0de-31d1-dd00F0305000
#define UUID_IMidiNetworkHostUpdateResponse                     8087b303-0519-c0de-31d1-dd00F0306000

#define UUID_IMidiNetworkClientConnectConfig                    8087b303-0519-c0de-31d1-dd00F0307000
//#define UUID_IMidiNetworkClientConnectConfigFactory             8087b303-0519-c0de-31d1-ff00F0307000

#define UUID_IMidiNetworkClientConnectResponse                  8087b303-0519-c0de-31d1-dd00F0308000

#define UUID_IMidiNetworkClientDisconnectConfig                 8087b303-0519-c0de-31d1-dd00F0309000
#define UUID_IMidiNetworkClientDisconnectConfigFactory          8087b303-0519-c0de-31d1-ff00F0309000

#define UUID_IMidiNetworkClientDisconnectResponse               8087b303-0519-c0de-31d1-dd00F030A000

#define UUID_IMidiNetworkClientMatchCriteria                    8087b303-0519-c0de-31d1-dd00F030B000
//#define UUID_IMidiNetworkClientMatchCriteriaFactory             8087b303-0519-c0de-31d1-ff00F030B000

#define UUID_IMidiNetworkConfiguredHost                         8087b303-0519-c0de-31d1-dd00F030C000
#define UUID_IMidiNetworkConfiguredClient                       8087b303-0519-c0de-31d1-dd00F030D000
#define UUID_IMidiNetworkPendingRemoteClient                    8087b303-0519-c0de-31d1-dd00F030E000

#define UUID_IMidiNetworkRemoteClientApprovalConfig             8087b303-0519-c0de-31d1-dd00F030F000
#define UUID_IMidiNetworkRemoteClientApprovalConfigFactory      8087b303-0519-c0de-31d1-ff00F030F000

#define UUID_IMidiNetworkRemoteClientApprovalResponse           8087b303-0519-c0de-31d1-dd00F0310000

#define UUID_IMidiNetworkAdvertisedHost                         8087b303-0519-c0de-31d1-dd00F0311000

#define UUID_IMidiNetworkAdvertisedHostWatcher                  8087b303-0519-c0de-31d1-dd00F0312000
#define UUID_IMidiNetworkAdvertisedHostWatcherStatics           8087b303-0519-c0de-31d1-ee00F0312000

#define UUID_IMidiNetworkAdvertisedHostAddedEventArgs           8087b303-0519-c0de-31d1-dd00F0313000
#define UUID_IMidiNetworkAdvertisedHostRemovedEventArgs         8087b303-0519-c0de-31d1-dd00F0314000
#define UUID_IMidiNetworkAdvertisedHostUpdatedEventArgs         8087b303-0519-c0de-31d1-dd00F0315000

#define UUID_IMidiNetworkHostConnection                         8087b303-0519-c0de-31d1-dd00F0316000

#define UUID_IMidiNetworkRemoteClientDisconnectConfig           8087b303-0519-c0de-31d1-dd00F0317000
#define UUID_IMidiNetworkRemoteClientDisconnectConfigFactory    8087b303-0519-c0de-31d1-ff00F0317000

#define UUID_IMidiNetworkRemoteClientDisconnectResponse         8087b303-0519-c0de-31d1-dd00F0318000

#define UUID_IMidiNetworkTransportSettings                      8087b303-0519-c0de-31d1-dd00F0319000
#define UUID_IMidiNetworkTransportSettingsStatics               8087b303-0519-c0de-31d1-ee00F0319000
//#define UUID_IMidiNetworkTransportSettingsFactory               8087b303-0519-c0de-31d1-ff00F0319000

#define UUID_IMidiNetworkHostUpdateConfig                       8087b303-0519-c0de-31d1-dd00F031A000
#define UUID_IMidiNetworkHostUpdateConfigFactory                8087b303-0519-c0de-31d1-ff00F031A000

#define UUID_IMidiNetworkClientUpdateConfig                     8087b303-0519-c0de-31d1-dd00F031B000
#define UUID_IMidiNetworkClientUpdateConfigFactory              8087b303-0519-c0de-31d1-ff00F031B000
#define UUID_IMidiNetworkClientUpdateResponse                   8087b303-0519-c0de-31d1-dd00F031C000

#define UUID_IMidiNetworkKnownRemoteClient                      8087b303-0519-c0de-31d1-dd00F031D000
#define UUID_IMidiNetworkKnownRemoteClientFactory               8087b303-0519-c0de-31d1-ff00F031D000

#define UUID_IMidiNetworkHostKnownClientsConfig                 8087b303-0519-c0de-31d1-dd00F031E000
#define UUID_IMidiNetworkHostKnownClientsConfigFactory          8087b303-0519-c0de-31d1-ff00F031E000

#define UUID_IMidiNetworkRemoteClientForgetConfig               8087b303-0519-c0de-31d1-dd00F031F000
#define UUID_IMidiNetworkRemoteClientForgetConfigFactory        8087b303-0519-c0de-31d1-ff00F031F000

#define UUID_IMidiNetworkRemoteClientForgetResponse             8087b303-0519-c0de-31d1-dd00F0320000

#define UUID_IMidiNetworkSavedHost                              8087b303-0519-c0de-31d1-dd00F0321000
#define UUID_IMidiNetworkSavedClient                            8087b303-0519-c0de-31d1-dd00F0322000

#define UUID_IMidiNetworkRemoteClientSettings                   8087b303-0519-c0de-31d1-dd00F0323000
#define UUID_IMidiNetworkRemoteClientSettingsFactory            8087b303-0519-c0de-31d1-ff00F0323000
#define UUID_IMidiNetworkHostRemoteClientSettingsConfig         8087b303-0519-c0de-31d1-dd00F0324000
#define UUID_IMidiNetworkHostRemoteClientSettingsConfigFactory  8087b303-0519-c0de-31d1-ff00F0324000

// MidiTransportsNetworkApiContract 2, added after Preview 11
#define UUID_IMidiNetworkMidi1PortGroup                         8087b303-0519-c0de-31d1-dd00F0325000
#define UUID_IMidiNetworkMidi1PortGroupFactory                  8087b303-0519-c0de-31d1-ff00F0325000
#define UUID_IMidiNetworkRefusedRemoteClient                   8087b303-0519-c0de-31d1-dd00F0326000

// MidiTransportsNetworkApiContract 2, added after Preview 11
#define UUID_IMidiNetworkHostCreationConfig2                    8087b303-0519-c0de-31d1-dd00F0302002
#define UUID_IMidiNetworkHostUpdateConfig2                      8087b303-0519-c0de-31d1-dd00F031A002
#define UUID_IMidiNetworkConfiguredHost2                        8087b303-0519-c0de-31d1-dd00F030C002
#define UUID_IMidiNetworkSavedHost2                             8087b303-0519-c0de-31d1-dd00F0321002
#define UUID_IMidiNetworkHostConnection2                        8087b303-0519-c0de-31d1-dd00F0316002
#define UUID_IMidiNetworkRemoteClientSettings2                  8087b303-0519-c0de-31d1-dd00F0323002
#define UUID_IMidiNetworkClientConnectConfig2                   8087b303-0519-c0de-31d1-dd00F0307002
#define UUID_IMidiNetworkClientUpdateConfig2                    8087b303-0519-c0de-31d1-dd00F031B002
#define UUID_IMidiNetworkConfiguredClient2                      8087b303-0519-c0de-31d1-dd00F030D002
#define UUID_IMidiNetworkSavedClient2                           8087b303-0519-c0de-31d1-dd00F0322002

// ============================================================================
// Windows.Devices.Midi2.Transports.Virtual : Interface number 00F04

#define UUID_IMidiStreamConfigRequestReceivedEventArgs		    8087b303-0519-c0de-31d1-dd00F0401000
#define UUID_IMidiVirtualDevice								    8087b303-0519-c0de-31d1-dd00F0402000

#define UUID_IMidiVirtualDeviceCreationConfig				    8087b303-0519-c0de-31d1-dd00F0403000
#define UUID_IMidiVirtualDeviceCreationConfigFactory		    8087b303-0519-c0de-31d1-ff00F0403000

#define UUID_IMidiVirtualDeviceManagerStatics				    8087b303-0519-c0de-31d1-ee00F0404000

#define UUID_IMidiVirtualDeviceClientEndpointInUseChangedEventArgs   8087b303-0519-c0de-31d1-dd00F0405000


// ============================================================================
// Windows.Devices.Midi2.Transports.Bluetooth : Interface number 00F05
// One namespace covers BLE MIDI 1.0 and 2.0. Which one a device speaks is an internal detail
// apart from the read-only protocol, and the choice of what to advertise as a peripheral.

#define UUID_IMidiBluetoothTransportManagerStatics              8087b303-0519-c0de-31d1-ee00F0501000

#define UUID_IMidiBluetoothDeviceInformation                    8087b303-0519-c0de-31d1-dd00F0502000

#define UUID_IMidiBluetoothDeviceConnectConfig                  8087b303-0519-c0de-31d1-dd00F0503000
#define UUID_IMidiBluetoothDeviceConnectConfigFactory           8087b303-0519-c0de-31d1-ff00F0503000

#define UUID_IMidiBluetoothDeviceConnectResponse                8087b303-0519-c0de-31d1-dd00F0504000

#define UUID_IMidiBluetoothDeviceDisconnectConfig               8087b303-0519-c0de-31d1-dd00F0505000
#define UUID_IMidiBluetoothDeviceDisconnectConfigFactory        8087b303-0519-c0de-31d1-ff00F0505000

#define UUID_IMidiBluetoothDeviceDisconnectResponse             8087b303-0519-c0de-31d1-dd00F0506000

#define UUID_IMidiBluetoothPeripheralConfig                     8087b303-0519-c0de-31d1-dd00F0507000
#define UUID_IMidiBluetoothPeripheralConfigFactory              8087b303-0519-c0de-31d1-ff00F0507000

#define UUID_IMidiBluetoothPeripheralResponse                   8087b303-0519-c0de-31d1-dd00F0508000

#define UUID_IMidiBluetoothPeripheralStatus                     8087b303-0519-c0de-31d1-dd00F0509000
#define UUID_IMidiBluetoothPeripheralClient                     8087b303-0519-c0de-31d1-dd00F050A000
#define UUID_IMidiBluetoothRadioInformation                     8087b303-0519-c0de-31d1-dd00F050B000

#define UUID_IMidiBluetoothPeripheralClientDecisionResponse      8087b303-0519-c0de-31d1-dd00F050C000

#define UUID_IMidiBluetoothRememberedClient                     8087b303-0519-c0de-31d1-dd00F050D000

#define UUID_IMidiBluetoothPeripheralClientListConfig           8087b303-0519-c0de-31d1-dd00F050E000
#define UUID_IMidiBluetoothPeripheralClientListConfigFactory    8087b303-0519-c0de-31d1-ff00F050E000
#define UUID_IMidiBluetoothOfflineRetentionConfig               8087b303-0519-c0de-31d1-dd00F050F000
#define UUID_IMidiBluetoothOfflineRetentionConfigFactory        8087b303-0519-c0de-31d1-ff00F050F000

#define UUID_IMidiBluetoothSavedDevice                          8087b303-0519-c0de-31d1-dd00F0511000

// MidiTransportsBluetoothApiContract 2, added after Preview 11
#define UUID_IMidiBluetoothIncomingTimingConfig                 8087b303-0519-c0de-31d1-dd00F0512000
#define UUID_IMidiBluetoothIncomingTimingConfigFactory          8087b303-0519-c0de-31d1-ff00F0512000

// MidiTransportsBluetoothApiContract 2, added after Preview 11
#define UUID_IMidiBluetoothTransportManagerStatics2             8087b303-0519-c0de-31d1-ee00F0501002
#define UUID_IMidiBluetoothDeviceInformation2                   8087b303-0519-c0de-31d1-dd00F0502002
#define UUID_IMidiBluetoothSavedDevice2                         8087b303-0519-c0de-31d1-dd00F0511002


// ============================================================================
// Windows.Devices.Midi2.Transports.Synth : Interface number 00F06
// The built-in General MIDI synthesizer. One namespace, because there is one of it.

#define UUID_IMidiSynthManagerStatics                           8087b303-0519-c0de-31d1-ee00F0601000

#define UUID_IMidiSynthConfig                                   8087b303-0519-c0de-31d1-dd00F0602000
#define UUID_IMidiSynthConfigFactory                            8087b303-0519-c0de-31d1-ff00F0602000

#define UUID_IMidiSynthStatus                                   8087b303-0519-c0de-31d1-dd00F0603000

#define UUID_IMidiSynthSoundSetInfo                             8087b303-0519-c0de-31d1-dd00F0604000
#define UUID_IMidiSynthDrumKitInfo                              8087b303-0519-c0de-31d1-dd00F0605000
#define UUID_IMidiSynthInstrumentInfo                           8087b303-0519-c0de-31d1-dd00F0606000


// ============================================================================
// Windows.Devices.Midi2.Transports.Rtp : Interface number 00F07
// RTP-MIDI (IETF RFC 6295) with Apple's session protocol. Shapes follow Transports.Network.

#define UUID_IMidiRtpTransportManagerStatics                    8087b303-0519-c0de-31d1-ee00F0701000

#define UUID_IMidiRtpHostCreationConfig                         8087b303-0519-c0de-31d1-dd00F0702000
#define UUID_IMidiRtpHostCreationResponse                       8087b303-0519-c0de-31d1-dd00F0703000
#define UUID_IMidiRtpHostRemovalConfig                          8087b303-0519-c0de-31d1-dd00F0704000
#define UUID_IMidiRtpHostRemovalConfigFactory                   8087b303-0519-c0de-31d1-ff00F0704000
#define UUID_IMidiRtpHostRemovalResponse                        8087b303-0519-c0de-31d1-dd00F0705000
#define UUID_IMidiRtpHostUpdateResponse                         8087b303-0519-c0de-31d1-dd00F0706000

#define UUID_IMidiRtpClientConnectConfig                        8087b303-0519-c0de-31d1-dd00F0707000
#define UUID_IMidiRtpClientConnectResponse                      8087b303-0519-c0de-31d1-dd00F0708000
#define UUID_IMidiRtpClientDisconnectConfig                     8087b303-0519-c0de-31d1-dd00F0709000
#define UUID_IMidiRtpClientDisconnectConfigFactory              8087b303-0519-c0de-31d1-ff00F0709000
#define UUID_IMidiRtpClientDisconnectResponse                   8087b303-0519-c0de-31d1-dd00F070A000
#define UUID_IMidiRtpClientMatchCriteria                        8087b303-0519-c0de-31d1-dd00F070B000

#define UUID_IMidiRtpConfiguredHost                             8087b303-0519-c0de-31d1-dd00F070C000
#define UUID_IMidiRtpConfiguredClient                           8087b303-0519-c0de-31d1-dd00F070D000
#define UUID_IMidiRtpConnection                                 8087b303-0519-c0de-31d1-dd00F070E000
#define UUID_IMidiRtpAdvertisedHost                             8087b303-0519-c0de-31d1-dd00F070F000

#define UUID_IMidiRtpPendingRemoteClient                        8087b303-0519-c0de-31d1-dd00F0710000
#define UUID_IMidiRtpRemoteClientApprovalConfig                 8087b303-0519-c0de-31d1-dd00F0711000
#define UUID_IMidiRtpRemoteClientApprovalConfigFactory          8087b303-0519-c0de-31d1-ff00F0711000
#define UUID_IMidiRtpRemoteClientApprovalResponse               8087b303-0519-c0de-31d1-dd00F0712000
#define UUID_IMidiRtpRemoteClientDisconnectConfig               8087b303-0519-c0de-31d1-dd00F0713000
#define UUID_IMidiRtpRemoteClientDisconnectConfigFactory        8087b303-0519-c0de-31d1-ff00F0713000
#define UUID_IMidiRtpRemoteClientDisconnectResponse             8087b303-0519-c0de-31d1-dd00F0714000
#define UUID_IMidiRtpRemoteClientForgetConfig                   8087b303-0519-c0de-31d1-dd00F0715000
#define UUID_IMidiRtpRemoteClientForgetConfigFactory            8087b303-0519-c0de-31d1-ff00F0715000
#define UUID_IMidiRtpRemoteClientForgetResponse                 8087b303-0519-c0de-31d1-dd00F0716000
#define UUID_IMidiRtpKnownRemoteClient                          8087b303-0519-c0de-31d1-dd00F0717000
#define UUID_IMidiRtpKnownRemoteClientFactory                   8087b303-0519-c0de-31d1-ff00F0717000
#define UUID_IMidiRtpHostKnownClientsConfig                     8087b303-0519-c0de-31d1-dd00F0718000
#define UUID_IMidiRtpHostKnownClientsConfigFactory              8087b303-0519-c0de-31d1-ff00F0718000
#define UUID_IMidiRtpSavedHost                                  8087b303-0519-c0de-31d1-dd00F0719000
#define UUID_IMidiRtpSavedClient                                8087b303-0519-c0de-31d1-dd00F071A000
#define UUID_IMidiRtpRemoteClientSettings                       8087b303-0519-c0de-31d1-dd00F071B000
#define UUID_IMidiRtpRemoteClientSettingsFactory                8087b303-0519-c0de-31d1-ff00F071B000
#define UUID_IMidiRtpHostRemoteClientSettingsConfig             8087b303-0519-c0de-31d1-dd00F071C000
#define UUID_IMidiRtpHostRemoteClientSettingsConfigFactory      8087b303-0519-c0de-31d1-ff00F071C000

// MidiTransportsRtpApiContract 2, added after Preview 11
#define UUID_IMidiRtpClientConnectConfig2                       8087b303-0519-c0de-31d1-dd00F0707002
#define UUID_IMidiRtpConfiguredClient2                          8087b303-0519-c0de-31d1-dd00F070D002
#define UUID_IMidiRtpSavedClient2                               8087b303-0519-c0de-31d1-dd00F071A002
#define UUID_IMidiRtpHostCreationConfig2                        8087b303-0519-c0de-31d1-dd00F0702002
#define UUID_IMidiRtpConfiguredHost2                            8087b303-0519-c0de-31d1-dd00F070C002
#define UUID_IMidiRtpConnection2                                8087b303-0519-c0de-31d1-dd00F070E002
#define UUID_IMidiRtpSavedHost2                                 8087b303-0519-c0de-31d1-dd00F0719002
#define UUID_IMidiRtpRemoteClientSettings2                      8087b303-0519-c0de-31d1-dd00F071B002


#endif
